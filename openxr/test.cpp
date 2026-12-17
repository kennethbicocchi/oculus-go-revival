// NativeActivity smoke test for the in-process Pacific backend. No system
// loader or operating-system registration required.
#include <android_native_app_glue.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <VrApi_Types.h>
#include <math.h>
#include <string.h>
#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#ifdef PACIFIC_JAVA_HOST
#include <unistd.h>
#include <android/native_window_jni.h>
#include <GLES2/gl2ext.h>
extern "C" XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance, const char*, PFN_xrVoidFunction*);
#define lookupXR xrGetInstanceProcAddr
#else
#define lookupXR hxGetInstanceProcAddr
extern "C" void pacificSetup(ANativeWindow*, ovrJava*);
extern "C" XRAPI_ATTR XrResult XRAPI_CALL hxGetInstanceProcAddr(XrInstance, const char*, PFN_xrVoidFunction*);

#endif

namespace {
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "PacificTest", __VA_ARGS__)
#define ERROR(...) __android_log_print(ANDROID_LOG_ERROR, "PacificTest", __VA_ARGS__)
#define CHECK(call) do { XrResult result_ = (call); if (XR_FAILED(result_)) { \
    ERROR("%s failed: %d", #call, result_); return false; } } while (0)
#define XR_FUNCTIONS(F) \
    F(DestroyInstance) F(GetSystem) F(GetOpenGLESGraphicsRequirementsKHR) F(EnumerateViewConfigurationViews) \
    F(CreateSession) F(DestroySession) F(PollEvent) F(BeginSession) F(RequestExitSession) F(EndSession) \
    F(CreateReferenceSpace) F(DestroySpace) F(CreateSwapchain) F(DestroySwapchain) F(EnumerateSwapchainImages) \
    F(WaitFrame) F(BeginFrame) F(LocateViews) F(AcquireSwapchainImage) F(WaitSwapchainImage) \
    F(ReleaseSwapchainImage) F(EndFrame)

template<typename T> T info(XrStructureType type) {
    T value{};
    value.type = type;
    return value;
}

constexpr XrViewConfigurationType stereo = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
#ifdef PACIFIC_TEST_PACKED
constexpr bool packed = true;
#else
constexpr bool packed = false;
#endif

struct Eye {
    XrSwapchain chain;
    XrSwapchainImageOpenGLESKHR images[3]; // HyperXR's MAX_IMAGES
    uint32_t count;
};

struct Client {
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
    EGLConfig config;
    bool setup, running;
    GLuint program, fbo;
    GLint bounds, rotation, origin, index;
    XrInstance instance;
    XrSession session;
    XrSpace local;
    Eye eyes[2]; // Only eyes[0] owns a chain in packed mode.
    XrRect2Di rects[2];
    unsigned frames;

#define DECLARE(name) PFN_xr##name xr##name;
    XR_FUNCTIONS(DECLARE)
#undef DECLARE

    bool initialize(ANativeWindow*, ovrJava*);
    bool frame();
    bool draw(int, const XrView*, XrCompositionLayerProjectionView*);
    void close();
};

// Build a ray from each eye's actual FoV and predicted pose. The turquoise
// ring is at (0,0,-2) in LOCAL space. The two horizon ticks (left red, right
// green) make stereo output identifiable on a capture of the display.
static const char *vertex = R"(#version 300 es
uniform vec4 bounds, rotation;
out highp vec3 ray;
out highp vec2 uv;
void main() {
    uv = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    vec3 v = vec3(mix(bounds.xy, bounds.zw, uv), -1.0);
    vec3 t = 2.0 * cross(rotation.xyz, v);
    ray = v + rotation.w*t + cross(rotation.xyz, t);
})";
static const char *fragment = R"(#version 300 es
precision highp float;
in highp vec3 ray;
in highp vec2 uv;
uniform vec3 origin;
uniform int eye;
out vec4 color;
void main() {
    vec3 dir = normalize(ray);
    vec3 c = mix(vec3(0.045,0.23,0.34), vec3(0.008,0.02,0.075), smoothstep(0.,0.65,abs(dir.y)));
    if (dir.y < -0.025) {
        vec2 p = origin.xz - dir.xz * (origin.y + 1.4) / dir.y;
        vec2 lines = abs(fract(p + 0.5) - 0.5) / max(fwidth(p), vec2(0.001));
        float grid = 1.0 - smoothstep(0.25,1.4,min(lines.x,lines.y));
        c += vec3(0.05,0.2,0.3) * grid * smoothstep(0.05,0.32,-dir.y);
    }
    if (dir.z < -0.1) {
        vec2 p = origin.xy - dir.xy * (origin.z + 2.) / dir.z;
        float r = length(p);
        c = mix(c,vec3(0.20,0.98,0.81),1.0-smoothstep(0.010,0.015,abs(r-0.28)));
        c = mix(c,vec3(1.,0.72,0.27),1.0-smoothstep(0.025,0.03,r));
        vec2 ticks = abs(p);
        if (min(ticks.x,ticks.y) < 0.004 && r > 0.33 && r < 0.41) c = vec3(0.9);
    }
    if (abs(uv.y-0.69)<0.006 && abs(uv.x-0.5)<0.03)
        c = eye == 0 ? vec3(0.95,0.20,0.12) : vec3(0.08,0.95,0.38);
    color = vec4(c,1.0);
})";

static bool attach(GLuint program, GLenum type, const char* code) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &code, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) glAttachShader(program, shader);
    else {
        char log[1024] = {};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        ERROR("GLSL: %s", log);
    }
    glDeleteShader(shader);
    return ok;
}

#ifdef PACIFIC_JAVA_HOST
#include "host/pipe.h"
#endif

bool Client::initialize(ANativeWindow* window, ovrJava* java) {
    // Leave the real window to the compositor. Both surfaces must be supported
    // by this EGL config, with no MSAA or unnecessary depth/stencil buffers.
    const EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_RED_SIZE,8, EGL_GREEN_SIZE,8,
        EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_DEPTH_SIZE,0, EGL_STENCIL_SIZE,0,
        EGL_SAMPLES,0, EGL_NONE };
    const EGLint pb[] = { EGL_WIDTH,16, EGL_HEIGHT,16, EGL_NONE };
    const EGLint es[] = { EGL_CONTEXT_CLIENT_VERSION,3, EGL_NONE };
    EGLint count = 0;
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display,nullptr,nullptr) ||
        !eglChooseConfig(display,attrs,&config,1,&count) || count != 1 ||
        !(surface=eglCreatePbufferSurface(display,config,pb)) ||
        !(context=eglCreateContext(display,config,EGL_NO_CONTEXT,es)) ||
        !eglMakeCurrent(display,surface,surface,context)) {
        ERROR("EGL setup failed: 0x%x", eglGetError());
        return false;
    }
#ifdef PACIFIC_JAVA_HOST
    (void)window;
    PFN_xrInitializeLoaderKHR init = nullptr;
    CHECK(lookupXR(XR_NULL_HANDLE, "xrInitializeLoaderKHR", reinterpret_cast<PFN_xrVoidFunction*>(&init)));
    auto loader = info<XrLoaderInitInfoAndroidKHR>(XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR);
    loader.applicationVM = java->Vm;
    loader.applicationContext = java->ActivityObject;
    CHECK(init(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader)));
#else
    pacificSetup(window,java);
#endif
    setup = true;
    PFN_xrCreateInstance create = nullptr;
    CHECK(lookupXR(XR_NULL_HANDLE,"xrCreateInstance",reinterpret_cast<PFN_xrVoidFunction*>(&create)));
    auto android = info<XrInstanceCreateInfoAndroidKHR>(XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR);
    android.applicationVM = java->Vm;
    android.applicationActivity = java->ActivityObject;
    const char* extensions[] = {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
    auto ci = info<XrInstanceCreateInfo>(XR_TYPE_INSTANCE_CREATE_INFO);
    ci.next = &android;
    strcpy(ci.applicationInfo.applicationName,"Pacific stereo test");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,0);
    ci.enabledExtensionNames = extensions;
    ci.enabledExtensionCount = 2;
    CHECK(create(&ci,&instance));
#define LOAD(name) CHECK(lookupXR(instance,"xr" #name,reinterpret_cast<PFN_xrVoidFunction*>(&xr##name)));
    XR_FUNCTIONS(LOAD)
#undef LOAD

    auto system = info<XrSystemGetInfo>(XR_TYPE_SYSTEM_GET_INFO);
    system.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId id;
    CHECK(xrGetSystem(instance,&system,&id));
    auto requirements = info<XrGraphicsRequirementsOpenGLESKHR>(XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR);
    CHECK(xrGetOpenGLESGraphicsRequirementsKHR(instance,id,&requirements));
    auto binding = info<XrGraphicsBindingOpenGLESAndroidKHR>(XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR);
    binding.display = display;
    binding.config = config;
    binding.context = context;
    auto si = info<XrSessionCreateInfo>(XR_TYPE_SESSION_CREATE_INFO);
    si.systemId = id;
    si.next = &binding;
    CHECK(xrCreateSession(instance,&si,&session));
    auto space = info<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    space.poseInReferenceSpace.orientation.w = 1.f;
    CHECK(xrCreateReferenceSpace(session,&space,&local));

    XrViewConfigurationView views[2]{};
    for (auto& view : views) view.type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
    uint32_t n = 0;
    CHECK(xrEnumerateViewConfigurationViews(instance,id,stereo,2,&n,views));
    if (n != 2) return false;
    for (int i=0; i<2; ++i) {
        rects[i].extent = {int(views[i].recommendedImageRectWidth),
                           int(views[i].recommendedImageRectHeight)};
    }
    if (packed) {
        if (rects[1].extent.height != rects[0].extent.height) return false;
        rects[1].offset.x = rects[0].extent.width;
    }
    for (int i=0; i<(packed ? 1 : 2); ++i) {
        Eye& eye = eyes[i];
        auto sc = info<XrSwapchainCreateInfo>(XR_TYPE_SWAPCHAIN_CREATE_INFO);
        sc.format = GL_RGBA8;
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.width = views[i].recommendedImageRectWidth;
        sc.height = views[i].recommendedImageRectHeight;
        sc.arraySize = sc.faceCount = sc.mipCount = sc.sampleCount = 1;
        if (packed) sc.width += views[1].recommendedImageRectWidth;
        CHECK(xrCreateSwapchain(session,&sc,&eye.chain));
        for (auto& image : eye.images) image.type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
        CHECK(xrEnumerateSwapchainImages(eye.chain,3,&eye.count,
                                        reinterpret_cast<XrSwapchainImageBaseHeader*>(eye.images)));
        if (!eye.count || eye.count > 3) return false;
        LOG("chain=%d packed=%d size=%ux%u images=%u",i,packed,sc.width,sc.height,eye.count);
    }
    program = glCreateProgram();
    if (!attach(program,GL_VERTEX_SHADER,vertex) || !attach(program,GL_FRAGMENT_SHADER,fragment)) return false;
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program,GL_LINK_STATUS,&linked);
    if (!linked) {
        char log[1024] = {};
        glGetProgramInfoLog(program,sizeof(log),nullptr,log);
        ERROR("link: %s",log);
        return false;
    }
    bounds = glGetUniformLocation(program,"bounds");
    rotation = glGetUniformLocation(program,"rotation");
    origin = glGetUniformLocation(program,"origin");
    index = glGetUniformLocation(program,"eye");
#ifdef PACIFIC_JAVA_HOST
    if (!pipeTest.open(java->Env, config, rects[1].offset.x + rects[1].extent.width,
                       rects[0].extent.height)) return false;
#endif
    glGenFramebuffers(1,&fbo);
    return fbo && glGetError() == GL_NO_ERROR;
}

bool Client::draw(int chain, const XrView* views, XrCompositionLayerProjectionView* output) {
    Eye& eye = eyes[chain];
    auto acquire = info<XrSwapchainImageAcquireInfo>(XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO);
    uint32_t image;
    CHECK(xrAcquireSwapchainImage(eye.chain,&acquire,&image));
    auto wait = info<XrSwapchainImageWaitInfo>(XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO);
    wait.timeout = XR_INFINITE_DURATION;
    CHECK(xrWaitSwapchainImage(eye.chain,&wait));
    if (image >= eye.count) return false;
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,eye.images[image].image,0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
#ifdef PACIFIC_JAVA_HOST
    if (status == GL_FRAMEBUFFER_COMPLETE && !pipeTest.start()) status = GL_FRAMEBUFFER_UNDEFINED;
#endif
    if (status == GL_FRAMEBUFFER_COMPLETE) {
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.f,0.f,0.f,1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        // Acquire, clear and release exactly once per swapchain image.
        for (int i=chain; i<(packed ? 2 : chain+1); ++i) {
            const auto& view = views[i];
            auto& out = output[i];
            const auto& r = rects[i];
            glViewport(r.offset.x, r.offset.y, r.extent.width, r.extent.height);
            const auto& a = view.fov;
            const auto& q = view.pose.orientation;
            const auto& p = view.pose.position;
            glUniform4f(bounds,tanf(a.angleLeft),tanf(a.angleDown),tanf(a.angleRight),tanf(a.angleUp));
            glUniform4f(rotation,q.x,q.y,q.z,q.w);
            glUniform3f(origin,p.x,p.y,p.z);
            glUniform1i(index,i);
            glDrawArrays(GL_TRIANGLES,0,3);
            out.type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            out.pose = view.pose;
            out.fov = view.fov;
            out.subImage.swapchain = eye.chain;
            out.subImage.imageRect = r;
        }
#ifdef PACIFIC_JAVA_HOST
        if (!pipeTest.copy(fbo)) status = GL_FRAMEBUFFER_UNDEFINED;
#endif
    }
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glFlush();
    GLenum error = glGetError();
    auto release = info<XrSwapchainImageReleaseInfo>(XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO);
    CHECK(xrReleaseSwapchainImage(eye.chain,&release));
    if (status != GL_FRAMEBUFFER_COMPLETE || error != GL_NO_ERROR) {
        ERROR("chain=%d image=%u FBO=0x%x GL=0x%x",chain,image,status,error);
        return false;
    }
    return true;
}

#ifndef PACIFIC_JAVA_HOST
extern "C" int pacificSubmittedFrames();
#endif

bool Client::frame() {
    for (;;) {
        auto event = info<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
        XrResult result = xrPollEvent(instance,&event);
        if (result == XR_EVENT_UNAVAILABLE) break;
        CHECK(result);
        if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return false;
        if (event.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        auto state = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event)->state;
        LOG("session state=%d",state);
        if (state == XR_SESSION_STATE_READY && !running) {
            auto begin = info<XrSessionBeginInfo>(XR_TYPE_SESSION_BEGIN_INFO);
            begin.primaryViewConfigurationType = stereo;
            CHECK(xrBeginSession(session,&begin));
            running = true;
        } else if (state == XR_SESSION_STATE_STOPPING && running) {
            CHECK(xrEndSession(session));
            running = false;
#ifdef PACIFIC_JAVA_HOST
            // This Activity finishes on stop. Do not wait for another READY.
            return false;
#endif
        } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
            return false;
        }
    }
    if (!running) return true;

    auto wait = info<XrFrameWaitInfo>(XR_TYPE_FRAME_WAIT_INFO);
    auto state = info<XrFrameState>(XR_TYPE_FRAME_STATE);
    CHECK(xrWaitFrame(session,&wait,&state));
    auto begin = info<XrFrameBeginInfo>(XR_TYPE_FRAME_BEGIN_INFO);
    CHECK(xrBeginFrame(session,&begin));
    auto end = info<XrFrameEndInfo>(XR_TYPE_FRAME_END_INFO);
    end.displayTime = state.predictedDisplayTime;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    XrCompositionLayerProjectionView output[2]{};
    auto layer = info<XrCompositionLayerProjection>(XR_TYPE_COMPOSITION_LAYER_PROJECTION);
    const auto* base = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    if (state.shouldRender) {
        auto locate = info<XrViewLocateInfo>(XR_TYPE_VIEW_LOCATE_INFO);
        locate.space = local;
        locate.viewConfigurationType = stereo;
        locate.displayTime = state.predictedDisplayTime;
        auto poses = info<XrViewState>(XR_TYPE_VIEW_STATE);
        XrView views[2]{};
        for (auto& view : views) view.type = XR_TYPE_VIEW;
        uint32_t n;
        CHECK(xrLocateViews(session,&locate,&poses,2,&n,views));
        if (n == 2 && (poses.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) {
            if (!draw(0, views, output) || (!packed && !draw(1, views, output))) return false;
            layer.space = local;
            layer.views = output;
            layer.viewCount = 2;
            end.layers = &base;
            end.layerCount = 1;
        }
    }
    // HyperXR first synchronizes using empty frames, then requests rendering.
    CHECK(xrEndFrame(session,&end));
    if (end.layerCount && frames++ % 180 == 0) {
        auto q = output[0].pose.orientation;
#ifdef PACIFIC_JAVA_HOST
        LOG("projection=%u orientation=%.3f %.3f %.3f %.3f",frames,q.x,q.y,q.z,q.w);
#else
        LOG("projection=%u submitted=%d orientation=%.3f %.3f %.3f %.3f",
            frames,pacificSubmittedFrames(),q.x,q.y,q.z,q.w);
#endif
    }
    return true;
}

void Client::close() {
    if (running && XR_SUCCEEDED(xrRequestExitSession(session))) {
        // HyperXR enqueues STOPPING synchronously on request.
        for (;;) {
            auto event = info<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
            if (xrPollEvent(instance,&event) != XR_SUCCESS) break;
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED &&
                reinterpret_cast<const XrEventDataSessionStateChanged*>(&event)->state == XR_SESSION_STATE_STOPPING) {
                xrEndSession(session);
                break;
            }
        }
    }
#ifndef PACIFIC_JAVA_HOST
    if (setup) LOG("teardown projection=%u submitted=%d",frames,pacificSubmittedFrames());
#endif
#ifdef PACIFIC_JAVA_HOST
    pipeTest.close();
#endif
    if (fbo) glDeleteFramebuffers(1,&fbo);
    if (program) glDeleteProgram(program);
    for (auto& eye : eyes) if (eye.chain) xrDestroySwapchain(eye.chain);
    if (local) xrDestroySpace(local);
    if (session) xrDestroySession(session);
    if (instance && xrDestroyInstance) xrDestroyInstance(instance);
#ifndef PACIFIC_JAVA_HOST
    if (setup) pacificSetup(nullptr,nullptr);
#endif
    if (display) {
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if (context) eglDestroyContext(display,context);
        if (surface) eglDestroySurface(display,surface);
        eglTerminate(display);
    }
    *this = Client{};
}

#ifdef PACIFIC_JAVA_HOST
} // namespace

static bool stopping;
extern "C" JNIEXPORT void JNICALL
Java_org_chromium_components_webxr_XrSessionCoordinator_prepareSession(JNIEnv *, jclass) {
    __atomic_store_n(&stopping, false, __ATOMIC_RELEASE);
}
extern "C" JNIEXPORT void JNICALL
Java_org_chromium_components_webxr_XrSessionCoordinator_stopSession(JNIEnv *, jclass) {
    __atomic_store_n(&stopping, true, __ATOMIC_RELEASE);
}
extern "C" JNIEXPORT void JNICALL
Java_org_chromium_components_webxr_XrSessionCoordinator_render(JNIEnv *env, jclass, jobject activity) {
    ovrJava java{};
    java.Env = env;
    java.ActivityObject = activity;
    if (env->GetJavaVM(&java.Vm) != JNI_OK) return;
    Client client{};
    if (client.initialize(nullptr, &java)) {
        // Bound both the initial wait and the length of the probe.
        int remaining = 500;
        while (!__atomic_load_n(&stopping, __ATOMIC_ACQUIRE) && client.frames < 600 && client.frame()) {
            if (!client.running) {
                if (--remaining == 0) break;
                usleep(10000);
            }
        }
    }
    client.close();
    LOG("Java host shutdown complete");
}
#else
struct App {
    ovrJava java;
    Client client;
    bool resumed, failed;

    void finish(android_app* app) {
        failed = true;
        client.close();
        ANativeActivity_finish(app->activity);
    }
};

void command(android_app* app, int32_t cmd) {
    App& state = *static_cast<App*>(app->userData);
    switch (cmd) {
        case APP_CMD_RESUME: state.resumed = true; break;
        case APP_CMD_INIT_WINDOW: break;
        case APP_CMD_PAUSE:
        case APP_CMD_STOP:
        case APP_CMD_DESTROY: state.resumed = false; state.client.close(); return;
        case APP_CMD_TERM_WINDOW:
            // Release the compositor's window reference before glue acknowledges TERM_WINDOW.
            state.client.close();
            return;
        default: return;
    }
    if (state.resumed && app->window && !state.failed && !state.client.instance &&
        !state.client.initialize(app->window,&state.java)) {
        ERROR("startup failed");
        state.finish(app);
    }
}
} // namespace

extern "C" void android_main(android_app* app) {
    App state{};
    state.java.Vm = app->activity->vm;
    state.java.ActivityObject = app->activity->clazz;
    if (state.java.Vm->AttachCurrentThread(&state.java.Env,nullptr) != JNI_OK) {
        ERROR("JNI attach failed");
        state.failed = true;
        ANativeActivity_finish(app->activity);
    }
    app->userData = &state;
    app->onAppCmd = command;
    while (!app->destroyRequested) {
        android_poll_source* source = nullptr;
        int timeout = !state.client.instance ? -1 : state.client.running ? 0 : 10;
        int id = ALooper_pollOnce(timeout,nullptr,nullptr,reinterpret_cast<void**>(&source));
        if (id >= 0 && source) source->process(app,source);
        if (app->destroyRequested) break;
        if (state.client.instance && !state.client.frame()) state.finish(app);
    }
    state.client.close();
    if (state.java.Env) state.java.Vm->DetachCurrentThread();
}
#endif
