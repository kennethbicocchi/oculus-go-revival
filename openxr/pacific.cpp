// Local GLES proof of concept, one NativeActivity, one thread, one XR session.
// Use instead of the phone platform backend, with the app EGL pbuffer current.
// Restrict the test to a single opaque projection with one texture per eye.
#include "hx_runtime.h"
#include <android/log.h>
#include <android/native_window.h>
#include <GLES3/gl3.h>
#include <stdlib.h>
#include <string.h>
#include "VrApi.h"
#include "VrApi_Helpers.h"

#define INFO(...) __android_log_print(ANDROID_LOG_INFO, "PacificXR", __VA_ARGS__)
#define ERR(...) __android_log_print(ANDROID_LOG_ERROR, "PacificXR", __VA_ARGS__)

struct HxSessionGfx {
    ovrMobile *vr;
    long long index;
    bool predicted;
    double displayTime;
    ovrTracking2 tracking;
    HxSwapchainGfx *last[2];
    int stereoFrames;
};

struct HxSwapchainGfx {
    ovrTextureSwapChain *chain;
    int width, height;
};

namespace {
ovrJava activity{};
ANativeWindow *window;
HxSessionGfx session{};
HxConfig *viewer; // owned by this test's single XR instance, cleared by trackerStop()

void leave() {
    if (!session.vr) return;
    vrapi_LeaveVrMode(session.vr);
    session.vr = nullptr;
    INFO("Left VR after %d stereo submissions", session.stereoFrames);
}

// HyperXR's frame scheduler predicts independently. In this single-threaded
// test, latch VrApi's upcoming display time once per locate/render/end cycle.
// The projection layer must carry the exact head pose used by xrLocateViews.
void predict() {
    if (session.predicted) return;
    session.displayTime = vrapi_GetPredictedDisplayTime(session.vr, ++session.index);
    session.tracking = vrapi_GetPredictedTracking2(session.vr, session.displayTime);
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
    if (result < 0) ERR("SubmitFrame2 failed %d, frame %lld", result, session.index);
    return result >= 0;
}

void black(bool flush) {
    if (!submit(vrapi_DefaultLayerBlackProjection2(), flush) && flush) leave();
    session.last[0] = session.last[1] = nullptr;
}
} // namespace

extern "C" __attribute__((visibility("default")))
void pacificSetup(ANativeWindow *surface, ovrJava *java) {
    if (window) {
        leave();
        vrapi_Shutdown();
        ANativeWindow_release(window);
        window = nullptr;
        viewer = nullptr;
        activity = {};
    }
    session = {};
    if (!surface || !java) return;
    activity = *java;
    auto parms = vrapi_DefaultInitParms(&activity);
    int status = vrapi_Initialize(&parms);
    if (status != VRAPI_INITIALIZE_SUCCESS) {
        ERR("VrApi initialization failed %d", status);
        return;
    }
    ANativeWindow_acquire(surface);
    window = surface;
    INFO("VrApi initialized");
}

extern "C" __attribute__((visibility("default")))
int pacificSubmittedFrames() { return session.stereoFrames; }

namespace hxp {
int64_t nowNs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

void init(void*, void*) {} // Activity and native surface come from pacificSetup.

void loadConfig(HxConfig *c) {
    *c = {};
    c->ipdM = 0.064f;
    c->eyeWidthPx = c->eyeHeightPx = 1024;
    c->fovDeg = 90;
    c->refreshHz = 60;
    if (!window) return;
    viewer = c;
    int w = vrapi_GetSystemPropertyInt(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_TEXTURE_WIDTH);
    int h = vrapi_GetSystemPropertyInt(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_TEXTURE_HEIGHT);
    float fov = vrapi_GetSystemPropertyFloat(&activity, VRAPI_SYS_PROP_SUGGESTED_EYE_FOV_DEGREES_Y);
    float hz = vrapi_GetSystemPropertyFloat(&activity, VRAPI_SYS_PROP_DISPLAY_REFRESH_RATE);
    if (w > 0 && h > 0) { c->eyeWidthPx = w; c->eyeHeightPx = h; }
    if (fov > 30 && fov < 150) c->fovDeg = fov;
    if (hz > 30 && hz < 100) c->refreshHz = hz;
    INFO("Eye %dx%d FOV %.2f refresh %.2f", c->eyeWidthPx, c->eyeHeightPx, c->fovDeg, c->refreshHz);
}

void trackerStart() {}
void trackerStop() { viewer = nullptr; }
void recenter() {} // The Go controls recentering.
void readInput(HxInput *out) { *out = {}; }
bool readHands(HxHandShared*, bool) { return false; }
void haptic(int, float, int64_t) {}
void passthroughWanted() {}

bool headPose(int64_t, const HxConfig& config, XrPosef *out) {
    *out = hx::identity();
    if (!session.vr) return false;
    predict();
    const ovrPosef& p = session.tracking.HeadPose.Pose;
    const auto& q = p.Orientation;
    out->orientation = {q.x, q.y, q.z, q.w};
    // VrApi and OpenXR use right-handed, -Z forward, +Y up. Preserve
    // VrApi's neck model. No room tracking or measured floor is available.
    out->position = {p.Position.x, p.Position.y + config.eyeHeightM, p.Position.z};
    bool valid = (session.tracking.Status & VRAPI_TRACKING_STATUS_ORIENTATION_TRACKED) && hx::poseValid(*out);
    if (session.index == 1 || session.index % 180 == 0)
        INFO("Frame %lld tracking=0x%x pose=(%.3f %.3f %.3f %.3f) valid=%d",
             session.index, session.tracking.Status, q.x, q.y, q.z, q.w, valid);
    return valid;
}

XrResult gfxCreateSession(const void *binding, HxSessionGfx **out) {
    if (!window) return XR_ERROR_INITIALIZATION_FAILED;
    if (session.vr) return XR_ERROR_LIMIT_REACHED;
    auto b = static_cast<const XrGraphicsBindingOpenGLESAndroidKHR*>(binding);
    if (!b || b->type != XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR ||
        !b->context || !b->display || b->context != eglGetCurrentContext() ||
        b->display != eglGetCurrentDisplay()) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto mode = vrapi_DefaultModeParms(&activity);
    mode.Flags &= ~VRAPI_MODE_FLAG_RESET_WINDOW_FULLSCREEN;
    mode.Flags |= VRAPI_MODE_FLAG_NATIVE_WINDOW;
    mode.Display = reinterpret_cast<size_t>(b->display);
    mode.ShareContext = reinterpret_cast<size_t>(b->context);
    mode.WindowSurface = reinterpret_cast<size_t>(window);
    session = {};
    session.vr = vrapi_EnterVrMode(&mode);
    if (!session.vr) {
        ERR("vrapi_EnterVrMode failed");
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    auto initial = vrapi_GetPredictedTracking2(session.vr, 0);
    float ipd = vrapi_GetInterpupillaryDistance(&initial);
    if (viewer && ipd > 0.04f && ipd < 0.09f) viewer->ipdM = ipd;
    INFO("Entered VR, IPD %.4f m", ipd);
    *out = &session;
    return XR_SUCCESS;
}

void gfxDestroySession(HxSessionGfx *s) { if (s == &session) leave(); }

XrResult gfxEnumerateFormats(int64_t *formats, uint32_t capacity, uint32_t *count) {
    *count = 1;
    if (capacity) {
        if (!formats) return XR_ERROR_VALIDATION_FAILURE;
        formats[0] = GL_RGBA8;
    }
    return XR_SUCCESS;
}

XrResult gfxCreateSwapchain(HxSessionGfx *g, const XrSwapchainCreateInfo *ci,
                            HxSwapchainGfx **out, uint32_t *count) {
    if (g != &session || !session.vr) return XR_ERROR_SESSION_LOST;
    if (ci->format != GL_RGBA8) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    if (ci->arraySize != 1 || ci->faceCount != 1 || ci->sampleCount != 1 ||
        ci->mipCount != 1 || ci->createFlags) return XR_ERROR_FEATURE_UNSUPPORTED;
    auto sc = static_cast<HxSwapchainGfx*>(calloc(1, sizeof(HxSwapchainGfx)));
    if (!sc) return XR_ERROR_OUT_OF_MEMORY;
    sc->width = ci->width;
    sc->height = ci->height;
    sc->chain = vrapi_CreateTextureSwapChain3(VRAPI_TEXTURE_TYPE_2D, GL_RGBA8,
                                             sc->width, sc->height, 1, 3);
    if (!sc->chain || vrapi_GetTextureSwapChainLength(sc->chain) != 3) {
        ERR("Cannot create triple-buffered eye texture");
        if (sc->chain) vrapi_DestroyTextureSwapChain(sc->chain);
        free(sc);
        return XR_ERROR_RUNTIME_FAILURE;
    }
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
    vrapi_DestroyTextureSwapChain(sc->chain);
    free(sc);
}

XrResult gfxEnumerateImages(HxSwapchainGfx *sc, uint32_t capacity, uint32_t *count,
                            XrSwapchainImageBaseHeader *images) {
    *count = 3;
    if (!capacity) return XR_SUCCESS;
    if (capacity < 3 || !images) return XR_ERROR_SIZE_INSUFFICIENT;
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
    if (viewCount != 2 || quadCount || pass.on) { black(false); return; }
    predict();
    ovrLayerProjection2 layer = vrapi_DefaultLayerProjection2();
    layer.HeadPose = session.tracking.HeadPose;
    for (int eye = 0; eye < 2; ++eye) {
        const HxComposeView& v = views[eye];
        const HxSwapchainGfx *sc = v.swapchain;
        if (!sc || v.imageIndex >= 3 || v.arraySlice || v.rect.offset.x || v.rect.offset.y ||
            v.rect.extent.width != sc->width || v.rect.extent.height != sc->height) {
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
    }
    if (submit(layer, false)) {
        g->last[0] = views[0].swapchain;
        g->last[1] = views[1].swapchain;
        if (++g->stereoFrames == 1) INFO("First stereo SubmitFrame2 accepted");
    }
}
} // namespace hxp
