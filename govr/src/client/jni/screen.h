// Shared VrApi surfaces for the streaming client and standalone cinema.
#pragma once
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include "VrApi.h"
#include "VrApi_Helpers.h"
#include "common.h"

namespace {
// ---------------------------------------------------------------- EGL

struct Egl {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface tinySurface = EGL_NO_SURFACE;

    bool Create() {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        eglInitialize(display, nullptr, nullptr);
        // Avoid eglChooseConfig: it may force MSAA on the warp target (see SDK samples).
        EGLConfig configs[1024];
        EGLint n = 0;
        eglGetConfigs(display, configs, 1024, &n);
        const EGLint want[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                               EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0,
                               EGL_SAMPLES, 0, EGL_NONE};
        for (int i = 0; i < n && !config; i++) {
            EGLint v = 0;
            eglGetConfigAttrib(display, configs[i], EGL_RENDERABLE_TYPE, &v);
            if (!(v & EGL_OPENGL_ES3_BIT_KHR)) continue;
            eglGetConfigAttrib(display, configs[i], EGL_SURFACE_TYPE, &v);
            if ((v & (EGL_WINDOW_BIT | EGL_PBUFFER_BIT)) != (EGL_WINDOW_BIT | EGL_PBUFFER_BIT))
                continue;
            int j = 0;
            for (; want[j] != EGL_NONE; j += 2) {
                eglGetConfigAttrib(display, configs[i], want[j], &v);
                if (v != want[j + 1]) break;
            }
            if (want[j] == EGL_NONE) config = configs[i];
        }
        if (!config) { LOGE("no suitable EGL config"); return false; }
        const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttribs);
        if (context == EGL_NO_CONTEXT) { LOGE("eglCreateContext failed"); return false; }
        const EGLint pbAttribs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        tinySurface = eglCreatePbufferSurface(display, config, pbAttribs);
        if (!eglMakeCurrent(display, tinySurface, tinySurface, context)) {
            LOGE("eglMakeCurrent failed");
            return false;
        }
        return true;
    }

    void Destroy() {
        if (display == EGL_NO_DISPLAY) return;
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        if (tinySurface != EGL_NO_SURFACE) eglDestroySurface(display, tinySurface);
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
    }
};

void QuatToEuler(const ovrQuatf& q, float* yaw, float* pitch, float* roll) {
    const float r2d = 180.0f / (float)M_PI;
    *yaw = atan2f(2.f * (q.w * q.y + q.x * q.z), 1.f - 2.f * (q.x * q.x + q.y * q.y)) * r2d;
    float s = 2.f * (q.w * q.x - q.y * q.z);
    *pitch = asinf(s > 1.f ? 1.f : (s < -1.f ? -1.f : s)) * r2d;
    *roll = atan2f(2.f * (q.w * q.z + q.x * q.y), 1.f - 2.f * (q.x * q.x + q.z * q.z)) * r2d;
}

// ---------------------------------------------------------------- video screen

// Curved screen placement. Defaults: 2 m radius, 100 degrees wide.
struct ScreenParams {
    float radius = 2.0f;
    float arcDeg = 100.0f;
    float pitchDeg = 0.0f;
    uint32_t recenterSeq = 0;
    bool showEnvironment = true;
    bool desktopOverVr = false;   // show the desktop screen on top of the SteamVR stream
    bool debugProjection = false; // show the desktop stream through the SteamVR layer path
    int equirect = 0;             // 0 flat screen, 1 360, 2 360 3D top/bottom, 3 180, 4 180 3D SBS
};

// Build a cylinder layer showing a texW x texH texture over arcDeg degrees.
ovrLayerCylinder2 BuildScreenLayer(ovrTextureSwapChain* chain, int texW, int texH,
                                   const ScreenParams& sp, float yawRad,
                                   const ovrTracking2& tracking) {
    ovrLayerCylinder2 layer = vrapi_DefaultLayerCylinder2();
    layer.Header.SrcBlend = VRAPI_FRAME_LAYER_BLEND_SRC_ALPHA;
    layer.Header.DstBlend = VRAPI_FRAME_LAYER_BLEND_ONE_MINUS_SRC_ALPHA;
    layer.Header.Flags |= VRAPI_FRAME_LAYER_FLAG_CLIP_TO_TEXTURE_RECT;
    layer.HeadPose = tracking.HeadPose;

    // density = texture pixels per full 360 degrees (see VrCompositor sample).
    const float density = texW * 360.0f / sp.arcDeg;
    const float r = sp.radius;
    const ovrMatrix4f scale = ovrMatrix4f_CreateScale(r, r * (float)texH * VRAPI_PI / density, r);
    const ovrMatrix4f rotX = ovrMatrix4f_CreateRotation(sp.pitchDeg * VRAPI_PI / 180.0f, 0, 0);
    const ovrMatrix4f rotY = ovrMatrix4f_CreateRotation(0, yawRad, 0);
    const ovrMatrix4f m1 = ovrMatrix4f_Multiply(&rotX, &scale);
    const ovrMatrix4f model = ovrMatrix4f_Multiply(&rotY, &m1);

    const float circScale = density * 0.5f / texW;
    const float circBias = -circScale * (0.5f * (1.0f - 1.0f / circScale));
    const float texScaleY = 0.5f;
    const float texBiasY = -texScaleY * (0.5f * (1.0f - (1.0f / texScaleY)));
    for (int eye = 0; eye < 2; eye++) {
        const ovrMatrix4f mv = ovrMatrix4f_Multiply(&tracking.Eye[eye].ViewMatrix, &model);
        layer.Textures[eye].TexCoordsFromTanAngles = ovrMatrix4f_Inverse(&mv);
        layer.Textures[eye].ColorSwapChain = chain;
        layer.Textures[eye].SwapChainIndex = 0;
        layer.Textures[eye].TextureMatrix.M[0][0] = circScale;
        layer.Textures[eye].TextureMatrix.M[0][2] = circBias;
        layer.Textures[eye].TextureMatrix.M[1][1] = texScaleY;
        layer.Textures[eye].TextureMatrix.M[1][2] = texBiasY;
        layer.Textures[eye].TextureRect = {0, 0, 1, 1};
    }
    return layer;
}

// 360/180 video on a world-fixed sphere. yawRad turns the sphere's front to where the user
// looked when recentering. mode: 1 360, 2 360 3D top/bottom, 3 180, 4 180 3D side-by-side.
// In this layer's texture space u spans 360 degrees and v runs top-down on decoder surfaces.
ovrLayerEquirect2 BuildEquirectLayer(ovrTextureSwapChain* chain, float yawRad, int mode) {
    ovrLayerEquirect2 layer = vrapi_DefaultLayerEquirect2();
    layer.HeadPose.Pose.Orientation = {0, 0, 0, 1};
    layer.TexCoordsFromTanAngles = ovrMatrix4f_CreateRotation(0.0f, -yawRad, 0.0f);
    if (mode >= 3) layer.Header.Flags |= VRAPI_FRAME_LAYER_FLAG_CLIP_TO_TEXTURE_RECT;
    for (int eye = 0; eye < 2; eye++) {
        auto& t = layer.Textures[eye];
        t.ColorSwapChain = chain;
        t.SwapChainIndex = 0;
        switch (mode) {
            case 2:  // top/bottom: left eye = v 0..0.5
                t.TextureMatrix.M[1][1] = 0.5f;
                t.TextureMatrix.M[1][2] = eye == 0 ? 0.0f : 0.5f;
                t.TextureRect = {0.0f, eye == 0 ? 0.0f : 0.5f, 1.0f, 0.5f};
                break;
            case 3:  // 180 mono: the image covers the front half, u 0.25..0.75
                t.TextureMatrix.M[0][0] = 2.0f;
                t.TextureMatrix.M[0][2] = -0.5f;
                t.TextureRect = {0.0f, 0.0f, 1.0f, 1.0f};
                break;
            case 4:  // 180 side-by-side: each eye half covers the front half of the sphere
                t.TextureMatrix.M[0][0] = 1.0f;
                t.TextureMatrix.M[0][2] = eye == 0 ? -0.25f : 0.25f;
                t.TextureRect = {eye * 0.5f, 0.0f, 0.5f, 1.0f};
                break;
            default:
                break;
        }
    }
    return layer;
}

// ---------------------------------------------------------------- 2D OSD panel

// Head-locked flat panel for menus and player status. The PC sends plain text (OSD message);
// Android's Canvas renders it (MainActivity.renderText) into a texture shown as a cylinder layer
// fixed to the view, so it stays flat and readable whatever the video projection is.
struct OsdPanel {
    static constexpr int kW = 1024, kH = 640;
    ovrTextureSwapChain* chain = nullptr;
    std::vector<uint8_t> pixels;
    jobject buffer = nullptr;
    jclass activityClass = nullptr;
    jmethodID render = nullptr;
    std::mutex mutex;
    std::string pending;
    bool dirty = false, visible = false;

    void Create(JNIEnv* env, jobject activity) {
        chain = vrapi_CreateTextureSwapChain3(VRAPI_TEXTURE_TYPE_2D, GL_RGBA8, kW, kH, 1, 1);
        if (!chain) { LOGE("osd: no swapchain"); return; }
        const GLuint tex = vrapi_GetTextureSwapChainHandle(chain, 0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        pixels.assign(kW * kH * 4, 0);
        buffer = env->NewGlobalRef(env->NewDirectByteBuffer(pixels.data(), pixels.size()));
        jclass cls = env->GetObjectClass(activity);
        activityClass = (jclass)env->NewGlobalRef(cls);
        render = env->GetStaticMethodID(activityClass, "renderText",
                                        "(Ljava/lang/String;IILjava/nio/ByteBuffer;)V");
        if (!render) { LOGE("osd: renderText not found"); env->ExceptionClear(); }
    }

    void SetText(const std::string& text) {  // any thread
        std::lock_guard<std::mutex> lock(mutex);
        if (text == pending) return;
        pending = text;
        dirty = true;
    }

    static jstring ToJString(JNIEnv* env, const std::string& s) {
        // UTF-8 -> UTF-16 (NewStringUTF expects modified UTF-8, which breaks on emoji).
        std::u16string out;
        for (size_t i = 0; i < s.size();) {
            uint32_t c = (uint8_t)s[i], n = 0;
            if (c < 0x80) n = 0; else if ((c >> 5) == 6) { c &= 0x1f; n = 1; }
            else if ((c >> 4) == 14) { c &= 0x0f; n = 2; } else { c &= 0x07; n = 3; }
            for (uint32_t k = 1; k <= n && i + k < s.size(); k++) c = (c << 6) | ((uint8_t)s[i + k] & 0x3f);
            i += n + 1;
            if (c >= 0x10000) {
                c -= 0x10000;
                out.push_back((char16_t)(0xD800 + (c >> 10)));
                out.push_back((char16_t)(0xDC00 + (c & 0x3ff)));
            } else {
                out.push_back((char16_t)c);
            }
        }
        return env->NewString((const jchar*)out.data(), (jsize)out.size());
    }

    void Update(JNIEnv* env) {  // main (GL) thread
        if (!chain) return;
        std::string text;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!dirty) return;
            dirty = false;
            text = pending;
        }
        visible = !text.empty();
        if (!visible || !render) return;
        jstring js = ToJString(env, text);
        env->CallStaticVoidMethod(activityClass, render, js, kW, kH, buffer);
        env->DeleteLocalRef(js);
        if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); return; }
        glBindTexture(GL_TEXTURE_2D, vrapi_GetTextureSwapChainHandle(chain, 0));
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    // Flat-ish panel ~55 degrees wide, 1.5 m away, slightly below eye level, fixed to the view.
    ovrLayerCylinder2 BuildLayer() const {
        ScreenParams sp;
        sp.radius = 1.5f;
        sp.arcDeg = 55.0f;
        sp.pitchDeg = -6.0f;
        ovrTracking2 headSpace = {};
        headSpace.HeadPose.Pose.Orientation.w = 1.0f;
        headSpace.Eye[0].ViewMatrix = ovrMatrix4f_CreateIdentity();
        headSpace.Eye[1].ViewMatrix = ovrMatrix4f_CreateIdentity();
        ovrLayerCylinder2 layer = BuildScreenLayer(chain, kW, kH, sp, 0.0f, headSpace);
        layer.Header.Flags |= VRAPI_FRAME_LAYER_FLAG_FIXED_TO_VIEW;
        layer.Header.SrcBlend = VRAPI_FRAME_LAYER_BLEND_ONE;  // Android bitmaps are premultiplied
        layer.Header.DstBlend = VRAPI_FRAME_LAYER_BLEND_ONE_MINUS_SRC_ALPHA;
        return layer;
    }
};

}  // namespace
