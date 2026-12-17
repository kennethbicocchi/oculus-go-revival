// Local GLES/Vulkan proof of concept, one Activity, one XR thread, one XR session.
// Shared by the in-app demo and the separate broker-discoverable runtime.
// Restrict the test to a single opaque projection with separate or packed eye images.
#ifdef PACIFIC_VULKAN
#include "runtime/vk.h"
#else
#include "hx_runtime.h"
#endif
#include <android/log.h>
#include <android/native_window_jni.h>
#include <GLES3/gl3.h>
#include <stdlib.h>
#include <string.h>
#include "VrApi.h"
#include "VrApi_Helpers.h"
#include "subrect.h"
#include "pacing.h"

#define INFO(...) __android_log_print(ANDROID_LOG_INFO, "PacificXR", __VA_ARGS__)
#define ERR(...) __android_log_print(ANDROID_LOG_ERROR, "PacificXR", __VA_ARGS__)

struct HxSessionGfx {
    EGLDisplay display;
    EGLContext context;
    ovrMobile *vr;
    long long index;
    bool predicted;
    bool submitFailed;
    XrTime clockOffset, predictedTime;
    long long loggedFrame;
    double displayTime;
    ovrTracking2 tracking;
    HxSwapchainGfx *last[2];
    int stereoFrames;
};

struct HxSwapchainGfx {
    ovrTextureSwapChain *chain;
    int width, height;
#ifdef PACIFIC_VULKAN
    go_vk::Chain vk;
#endif
};

#ifdef PACIFIC_VULKAN
bool pacificTransfer(HxSwapchainGfx *sc, uint32_t i, bool acquire) {
    return go_vk::path == go_vk::Path::GLES || go_vk::transfer(sc->vk, i, acquire);
}
#endif

static bool nativeVk() {
#ifdef PACIFIC_VULKAN
    return go_vk::path == go_vk::Path::Native;
#else
    return false;
#endif
}

namespace {
ovrJava activity{};
ANativeWindow *window;
ANativeWindow *directWindow; // Held by the original single-app demo only.
bool initialized;
jfieldID holderId, resumedId;
jmethodID getSurfaceId, validId, goSurfaceId;
bool attached;

// The NDK sample detaches its app thread before the session destructor runs.
JNIEnv *envForThread() {
    JNIEnv *env = nullptr;
    if (!activity.Vm) return nullptr;
    if (activity.Vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (activity.Vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
        attached = true;
    }
    activity.Env = env;
    return env;
}

bool jniFailed(JNIEnv *env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

bool lookupWindow(JNIEnv *env, jobject obj) {
    goSurfaceId = nullptr;
    jclass cls = env->FindClass("android/app/NativeActivity");
    if (jniFailed(env) || !cls) return false;
    if (env->IsInstanceOf(obj, cls)) {
        holderId = env->GetFieldID(cls, "mCurSurfaceHolder", "Landroid/view/SurfaceHolder;");
        if (!jniFailed(env) && holderId)
            resumedId = env->GetFieldID(cls, "mResumed", "Z");
        env->DeleteLocalRef(cls);
        if (jniFailed(env) || !holderId || !resumedId) return false;
        cls = env->FindClass("android/view/SurfaceHolder");
        if (jniFailed(env) || !cls) return false;
        getSurfaceId = env->GetMethodID(cls, "getSurface", "()Landroid/view/Surface;");
        env->DeleteLocalRef(cls);
        if (jniFailed(env) || !getSurfaceId) return false;
    } else {
        env->DeleteLocalRef(cls);
        // An opt-in Java Activity publishes only a resumed presentation surface.
        // Resolve on this instance's class to respect the app's class loader.
        cls = env->FindClass("android/app/Activity");
        if (jniFailed(env) || !cls) return false;
        bool isActivity = env->IsInstanceOf(obj, cls);
        env->DeleteLocalRef(cls);
        if (!isActivity) return false;
        cls = env->GetObjectClass(obj);
        if (jniFailed(env) || !cls) return false;
        goSurfaceId = env->GetMethodID(cls, "goXrSurface", "()Landroid/view/Surface;");
        env->DeleteLocalRef(cls);
        if (jniFailed(env) || !goSurfaceId) {
            ERR("Requires API 25 NativeActivity or Activity with goXrSurface()");
            return false;
        }
    }
    cls = env->FindClass("android/view/Surface");
    if (jniFailed(env) || !cls) return false;
    validId = env->GetMethodID(cls, "isValid", "()Z");
    env->DeleteLocalRef(cls);
    return !jniFailed(env) && validId;
}

// Never traverse the Java Activity view tree on the XR thread.
ANativeWindow *resumedWindow(JNIEnv *env) {
    jobject surface;
    if (goSurfaceId) {
        surface = env->CallObjectMethod(activity.ActivityObject, goSurfaceId);
    } else {
        if (!env->GetBooleanField(activity.ActivityObject, resumedId)) return nullptr;
        jobject holder = env->GetObjectField(activity.ActivityObject, holderId);
        if (!holder) return nullptr;
        surface = env->CallObjectMethod(holder, getSurfaceId);
        env->DeleteLocalRef(holder);
    }
    if (jniFailed(env) || !surface) return nullptr;
    ANativeWindow *w = nullptr;
    bool valid = env->CallBooleanMethod(surface, validId);
    if (!jniFailed(env) && valid) w = ANativeWindow_fromSurface(env, surface);
    env->DeleteLocalRef(surface);
    if (jniFailed(env)) {
        if (w) ANativeWindow_release(w);
        return nullptr;
    }
    return w;
}

HxSessionGfx session{};
pacific::Pacing pacing{};
HxConfig *viewer; // owned by this test's single XR instance, cleared by trackerStop()

void leave() {
    if (session.vr) {
        envForThread();
        vrapi_LeaveVrMode(session.vr);
        session.vr = nullptr;
        INFO("Left VR after %d stereo submissions", session.stereoFrames);
    }
    if (window) ANativeWindow_release(window);
    window = nullptr;
    session.predicted = false;
    session.last[0] = session.last[1] = nullptr;
    session.index = 0;
    session.loggedFrame = 0;
}

// Latch one prediction per frame. The broker adapter exposes the predicted
// time through xrWaitFrame. The direct demo calls HyperXR's scheduler only.
void predict() {
    if (session.predicted) return;
    session.displayTime = vrapi_GetPredictedDisplayTime(session.vr, ++session.index);
    session.tracking = vrapi_GetPredictedTracking2(session.vr, session.displayTime);
    session.predictedTime = llround(session.displayTime * 1e9) + session.clockOffset;
    session.predicted = true;
}

bool submit(const ovrLayerProjection2& layer, bool flush) {
    predict();
    const ovrLayerHeader2 *layers[] = {&layer.Header};
    ovrSubmitFrameDescription2 frame{};
    frame.Flags = flush ? VRAPI_FRAME_FLAG_FLUSH : 0;
    frame.SwapInterval = 1;
    frame.FrameIndex = session.index;
    frame.DisplayTime = session.displayTime;
    frame.LayerCount = 1;
    frame.Layers = layers;
    ovrResult result = vrapi_SubmitFrame2(session.vr, &frame);
    session.predicted = false;
    session.submitFailed = result < 0;
    if (result < 0) ERR("SubmitFrame2 failed %d, frame %lld", result, session.index);
    return result >= 0;
}

void black(bool flush) {
    if (!submit(vrapi_DefaultLayerBlackProjection2(), flush) && flush) leave();
    session.last[0] = session.last[1] = nullptr;
}
} // namespace

// Acquire the activity only for an instance, never at loader enumeration time.
bool pacificActivity(JavaVM *vm, jobject obj) {
    if (!vm || !obj || activity.ActivityObject) return false;
    activity.Vm = vm;
    JNIEnv *env = envForThread();
    if (!env) return false;
    if (!directWindow && !lookupWindow(env, obj)) return false;
    activity.ActivityObject = env->NewGlobalRef(obj);
    if (jniFailed(env) || !activity.ActivityObject) return false;
    INFO("Acquired %s", goSurfaceId ? "Activity with goXrSurface()" : "NativeActivity");
    auto parms = vrapi_DefaultInitParms(&activity);
    if (nativeVk()) parms.GraphicsAPI = VRAPI_GRAPHICS_API_VULKAN_1;
    int status = vrapi_Initialize(&parms);
    initialized = status == VRAPI_INITIALIZE_SUCCESS;
    if (!initialized) ERR("VrApi initialization failed %d", status);
    else INFO("VrApi initialized");
    return initialized;
}

// Called from xrPollEvent on the rendering thread after Android event pumping.
// The client can create its session and allocate textures before a surface exists.
bool pacificSyncSurface() {
    if ((!session.context && !nativeVk()) || !initialized) return false;
    JNIEnv *env = envForThread();
    ANativeWindow *w = directWindow;
    if (w) ANativeWindow_acquire(w);
    else if (env) w = resumedWindow(env);
    if (w == window) {
        if (w) ANativeWindow_release(w);
        return session.vr != nullptr;
    }
    leave();
    if (!w) return false;
    window = w;
    ovrModeParmsVulkan vkMode{};
    auto &mode = vkMode.ModeParms;
#ifdef PACIFIC_VULKAN
    if (nativeVk()) vkMode = vrapi_DefaultModeParmsVulkan(&activity, uintptr_t(go_vk::queue));
    else
#endif
        mode = vrapi_DefaultModeParms(&activity);
    mode.Flags &= ~VRAPI_MODE_FLAG_RESET_WINDOW_FULLSCREEN;
    mode.Flags |= VRAPI_MODE_FLAG_NATIVE_WINDOW;
    mode.Display = reinterpret_cast<size_t>(session.display);
    mode.ShareContext = reinterpret_cast<size_t>(session.context);
    mode.WindowSurface = reinterpret_cast<size_t>(window);
    session.vr = vrapi_EnterVrMode(&mode);
    if (!session.vr) {
        ERR("vrapi_EnterVrMode failed");
        return false;
    }
    pacing.start(session.vr, viewer);
    // Express VrApi's display time in the monotonic clock used by OpenXR.
    XrTime start = hxp::nowNs();
    double vrNow = vrapi_GetTimeInSeconds();
    session.clockOffset = (start + hxp::nowNs()) / 2 - llround(vrNow * 1e9);
    auto initial = vrapi_GetPredictedTracking2(session.vr, 0);
    float ipd = vrapi_GetInterpupillaryDistance(&initial);
    if (viewer && ipd > 0.04f && ipd < 0.09f) viewer->ipdM = ipd;
    INFO("Entered VR, IPD %.4f m", ipd);
    return true;
}

XrTime pacificPrediction(XrTime previous) {
    if (!session.vr) return 0;
    predict();
    if (session.predictedTime <= previous) session.predictedTime = previous + 1;
    return session.predictedTime;
}

bool pacificSubmitFailed() { return session.submitFailed; }

// The direct demo owns an explicit surface and does not need broker discovery
// or JNI access to private framework fields.
extern "C" void pacificSetup(ANativeWindow *surface, ovrJava *java) {
    if (activity.Vm) hxp::trackerStop();
    if (!surface || !java) return;
    directWindow = surface;
    ANativeWindow_acquire(directWindow);
    if (!pacificActivity(java->Vm, java->ActivityObject)) hxp::trackerStop();
}

extern "C" int pacificSubmittedFrames() { return session.stereoFrames; }

namespace hxp {
int64_t nowNs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

void init(void*, void*) {} // The loader context may be an Application.

void loadConfig(HxConfig *c) {
    *c = {};
    c->ipdM = 0.064f;
    c->eyeWidthPx = c->eyeHeightPx = 1024;
    c->fovDeg = 90;
    c->refreshHz = 60;
    c->eyeHeightM = 1.6f; // nominal only
    if (!initialized) return;
    viewer = c;
    int w = vrapi_GetSystemPropertyInt(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_TEXTURE_WIDTH);
    int h = vrapi_GetSystemPropertyInt(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_TEXTURE_HEIGHT);
    float fov = vrapi_GetSystemPropertyFloat(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_FOV_DEGREES_Y);
    float hz = vrapi_GetSystemPropertyFloat(&activity, VRAPI_SYS_PROP_DISPLAY_REFRESH_RATE);
    if (w > 0 && h > 0) { c->eyeWidthPx = w; c->eyeHeightPx = h; }
#ifdef PACIFIC_VULKAN
    if (go_vk::path == go_vk::Path::Shared)
        c->eyeWidthPx = c->eyeHeightPx = go_vk::sharedExtent;
#endif
    if (fov > 30 && fov < 150) c->fovDeg = fov;
    if (hz > 30 && hz < 100) c->refreshHz = hz;
    INFO("Eye %dx%d FOV %.2f refresh %.2f", c->eyeWidthPx, c->eyeHeightPx, c->fovDeg, c->refreshHz);
}

void trackerStart() {}
void trackerStop() {
    leave();
    viewer = nullptr;
    if (directWindow) ANativeWindow_release(directWindow);
    directWindow = nullptr;
    auto env = envForThread();
    if (initialized) vrapi_Shutdown();
#ifdef PACIFIC_VULKAN
    go_vk::reset();
#endif
    initialized = false;
    if (env && activity.ActivityObject) env->DeleteGlobalRef(activity.ActivityObject);
    if (attached && activity.Vm) activity.Vm->DetachCurrentThread();
    attached = false;
    goSurfaceId = nullptr;
    activity = {};
}
void recenter() {} // The Go controls recentering.
void readInput(HxInput *out) { *out = {}; }
bool readHands(HxHandShared*, bool) { return false; }
void haptic(int, float, int64_t) {}
void passthroughWanted() {}

bool headPose(int64_t time, const HxConfig& config, XrPosef *out) {
    *out = hx::identity();
    if (!session.vr) return false;
    if (directWindow) predict();
    // Out-of-frame space queries must not reserve the next frame index.
    const bool latched = session.predicted && (directWindow || time == session.predictedTime);
    const ovrTracking2 tracking = latched ? session.tracking :
        vrapi_GetPredictedTracking2(session.vr, (time - session.clockOffset) * 1e-9);
    const ovrPosef& p = tracking.HeadPose.Pose;
    const auto& q = p.Orientation;
    out->orientation = {q.x, q.y, q.z, q.w};
    // VrApi and OpenXR use right-handed, -Z forward, +Y up. Preserve
    // VrApi's neck model. No room tracking or measured floor is available.
    out->position = {p.Position.x, p.Position.y + config.eyeHeightM, p.Position.z};
    bool valid = (tracking.Status & VRAPI_TRACKING_STATUS_ORIENTATION_TRACKED) && hx::poseValid(*out);
    if (latched && session.index != session.loggedFrame && (session.index == 1 || session.index % 180 == 0)) {
        INFO("Frame %lld tracking=0x%x pose=(%.3f %.3f %.3f %.3f) valid=%d",
             session.index, tracking.Status, q.x, q.y, q.z, q.w, valid);
        session.loggedFrame = session.index;
    }
    return valid;
}

XrResult gfxCreateSession(const void *binding, HxSessionGfx **out) {
    if (!initialized) return XR_ERROR_INITIALIZATION_FAILED;
    if (session.vr) return XR_ERROR_LIMIT_REACHED;
#ifdef PACIFIC_VULKAN
    if (go_vk::path != go_vk::Path::GLES) {
        auto b = static_cast<const XrGraphicsBindingVulkanKHR *>(binding);
        if (!b || b->type != XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR)
            return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        session = {};
        if (!go_vk::start(*b, session.display, session.context)) {
            go_vk::stop();
            return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        }
        INFO("Vulkan session created, waiting for resumed surface");
        *out = &session;
        return XR_SUCCESS;
    }
#endif
    auto b = static_cast<const XrGraphicsBindingOpenGLESAndroidKHR*>(binding);
    if (!b || b->type != XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR ||
        !b->context || !b->display || b->context != eglGetCurrentContext() ||
        b->display != eglGetCurrentDisplay()) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    session = {};
    session.display = b->display;
    session.context = b->context;
    if (directWindow) {
        if (!pacificSyncSurface()) {
            leave();
            session = {};
            return XR_ERROR_INITIALIZATION_FAILED;
        }
    } else INFO("Session created, waiting for resumed surface");
    *out = &session;
    return XR_SUCCESS;
}

void gfxDestroySession(HxSessionGfx *s) {
    if (s != &session) return;
    leave();
#ifdef PACIFIC_VULKAN
    if (go_vk::path != go_vk::Path::GLES) go_vk::stop();
#endif
    session = {};
}

static int64_t colorFormat() {
#ifdef PACIFIC_VULKAN
    if (go_vk::path != go_vk::Path::GLES) return VK_FORMAT_R8G8B8A8_UNORM;
#endif
    return GL_RGBA8;
}

XrResult gfxEnumerateFormats(int64_t *formats, uint32_t capacity, uint32_t *count) {
    *count = 1;
    if (capacity) {
        if (!formats) return XR_ERROR_VALIDATION_FAILURE;
        formats[0] = colorFormat();
    }
    return XR_SUCCESS;
}

XrResult gfxCreateSwapchain(HxSessionGfx *g, const XrSwapchainCreateInfo *ci,
                            HxSwapchainGfx **out, uint32_t *count) {
    if (g != &session || (!session.context && !nativeVk())) return XR_ERROR_SESSION_LOST;
    if (ci->format != colorFormat()) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
#ifdef PACIFIC_VULKAN
    if (go_vk::path == go_vk::Path::Shared &&
        (ci->width != go_vk::sharedExtent || ci->height != go_vk::sharedExtent))
        return XR_ERROR_FEATURE_UNSUPPORTED;
    constexpr XrSwapchainUsageFlags allowed =
        XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    if (go_vk::path != go_vk::Path::GLES && (ci->usageFlags & ~allowed))
        return XR_ERROR_FEATURE_UNSUPPORTED;
#endif
    if (ci->arraySize != 1 || ci->faceCount != 1 || ci->sampleCount != 1 ||
        ci->mipCount != 1 || ci->createFlags) return XR_ERROR_FEATURE_UNSUPPORTED;
    auto sc = static_cast<HxSwapchainGfx*>(calloc(1, sizeof(HxSwapchainGfx)));
    if (!sc) return XR_ERROR_OUT_OF_MEMORY;
    sc->width = ci->width;
    sc->height = ci->height;
    sc->chain = vrapi_CreateTextureSwapChain3(VRAPI_TEXTURE_TYPE_2D, nativeVk() ? ci->format : GL_RGBA8,
                                             sc->width, sc->height, 1, 3);
    if (!sc->chain || vrapi_GetTextureSwapChainLength(sc->chain) != 3) {
        ERR("Cannot create triple-buffered eye texture");
        if (sc->chain) vrapi_DestroyTextureSwapChain(sc->chain);
        free(sc);
        return XR_ERROR_RUNTIME_FAILURE;
    }
#ifdef PACIFIC_VULKAN
    if (go_vk::path != go_vk::Path::GLES) {
        if (!go_vk::setup(sc->vk, sc->chain, sc->width, sc->height)) {
            vrapi_DestroyTextureSwapChain(sc->chain);
            go_vk::discard(sc->vk);
            free(sc);
            return XR_ERROR_RUNTIME_FAILURE;
        }
        *out = sc;
        *count = 3;
        return XR_SUCCESS;
    }
#endif
    GLint saved;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
    for (int i = 0; i < 3; ++i) {
        glBindTexture(GL_TEXTURE_2D, vrapi_GetTextureSwapChainHandle(sc->chain, i));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, saved);
    *out = sc;
    *count = 3;
    return XR_SUCCESS;
}

void gfxDestroySwapchain(HxSwapchainGfx *sc) {
    if (!sc) return;
    if (session.vr && (session.last[0] == sc || session.last[1] == sc)) black(true);
#ifdef PACIFIC_VULKAN
    if (go_vk::queue) go_vk::drain(sc->vk);
#endif
    vrapi_DestroyTextureSwapChain(sc->chain);
#ifdef PACIFIC_VULKAN
    if (go_vk::queue) go_vk::discard(sc->vk);
#endif
    free(sc);
}

XrResult gfxEnumerateImages(HxSwapchainGfx *sc, uint32_t capacity, uint32_t *count,
                            XrSwapchainImageBaseHeader *images) {
    *count = 3;
    if (!capacity) return XR_SUCCESS;
    if (capacity < 3 || !images) return XR_ERROR_SIZE_INSUFFICIENT;
#ifdef PACIFIC_VULKAN
    if (go_vk::path != go_vk::Path::GLES) {
        auto textures = reinterpret_cast<XrSwapchainImageVulkanKHR *>(images);
        for (int i = 0; i < 3; ++i) {
            if (textures[i].type != XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR)
                return XR_ERROR_VALIDATION_FAILURE;
            textures[i].image = sc->vk.images[i].image;
        }
        return XR_SUCCESS;
    }
#endif
    auto textures = reinterpret_cast<XrSwapchainImageOpenGLESKHR*>(images);
    for (int i = 0; i < 3; ++i) {
        if (textures[i].type != XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR)
            return XR_ERROR_VALIDATION_FAILURE;
        textures[i].image = vrapi_GetTextureSwapChainHandle(sc->chain, i);
    }
    return XR_SUCCESS;
}

void gfxReleaseImage(HxSwapchainGfx*, uint32_t) {
    // SubmitFrame2 inserts the fence on the app's current GL context.
}

void gfxCompose(HxSessionGfx *g, const HxConfig&, const XrPosef&,
                const HxComposeView *views, uint32_t viewCount,
                const HxComposeQuad*, uint32_t quadCount, const HxPassthroughState& pass) {
    if (g != &session || !g->vr) return;
#ifdef PACIFIC_VULKAN
    if (!go_vk::ready()) { g->submitFailed = true; return; }
#endif
    if (viewCount != 2 || quadCount || pass.on) { black(false); return; }
    predict();
    ovrLayerProjection2 layer = vrapi_DefaultLayerProjection2();
    layer.HeadPose = session.tracking.HeadPose;
    for (int eye = 0; eye < 2; ++eye) {
        const HxComposeView& v = views[eye];
        const HxSwapchainGfx *sc = v.swapchain;
        if (!sc || v.imageIndex >= 3 || v.arraySlice ||
            !pacific::fits(v.rect, sc->width, sc->height)) {
            ERR("Unsupported eye subimage");
            black(false);
            return;
        }
        auto& texture = layer.Textures[eye];
        texture.ColorSwapChain = sc->chain;
        texture.SwapChainIndex = v.imageIndex;
        // The app rendered HyperXR's symmetric FOV. Map those exact tangents
        // to the image so the Go's compositor alone applies distortion.
        constexpr float nearZ = 0.1f;
        const ovrMatrix4f projection = ovrMatrix4f_CreateProjection(
            nearZ * tanf(v.fov.angleLeft), nearZ * tanf(v.fov.angleRight),
            nearZ * tanf(v.fov.angleDown), nearZ * tanf(v.fov.angleUp), nearZ, 0);
        texture.TexCoordsFromTanAngles = ovrMatrix4f_TanAngleMatrixFromProjection(&projection);
#ifdef PACIFIC_VULKAN
        if (go_vk::path != go_vk::Path::GLES)
            pacific::flipVulkanY(texture.TexCoordsFromTanAngles);
#endif
        pacific::mapEye(layer, eye, v.rect, sc->width, sc->height);
        if (!g->stereoFrames) {
            const auto& uv = texture.TextureRect;
            INFO("eye=%d texture=%dx%d rect=(%.4f %.4f %.4f %.4f)", eye, sc->width, sc->height,
                 uv.x, uv.y, uv.width, uv.height);
        }
    }
    if (submit(layer, false)) {
        pacing.record(activity);
        g->last[0] = views[0].swapchain;
        g->last[1] = views[1].swapchain;
        if (++g->stereoFrames == 1) INFO("First stereo SubmitFrame2 accepted");
    }
}
} // namespace hxp
