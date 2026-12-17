// Offscreen Android GLES 3 counterpart of the Vulkan stereo checkerboard.
// No native window, VrApi, surface present, device changes or driver swap.
#include "checker.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { EGL_ERROR = 1, NO_MULTIVIEW, GL_ERROR, SHADER_ERROR, READBACK_ERROR, TIMER_ERROR };

[[noreturn]] static void fail(int code, const char *step, unsigned detail) {
    fprintf(stderr, "%s failed (0x%x)\n", step, detail);
    exit(code);
}

static void glCheck(const char *step) {
    GLenum error = glGetError();
    if (error != GL_NO_ERROR) fail(GL_ERROR, step, error);
}

static void checkFbo(const char *step) {
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glCheck(step);
    if (status != GL_FRAMEBUFFER_COMPLETE) fail(GL_ERROR, step, status);
}

static bool extension(const char *name) {
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (int i = 0; i < n; ++i) {
        const char *s = (const char *)glGetStringi(GL_EXTENSIONS, i);
        if (s && !strcmp(name, s)) return true;
    }
    return false;
}

static void attach(GLuint program, GLenum type, const char *source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[2048] = {};
        glGetShaderInfoLog(shader, sizeof log, NULL, log);
        fprintf(stderr, "%s\n", log);
        fail(SHADER_ERROR, "compile", type);
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
}

static void useCheckerboard() {
    GLuint program = glCreateProgram();
    attach(program, GL_VERTEX_SHADER, R"(#version 300 es
#extension GL_OVR_multiview2 : require
layout(num_views = 2) in;
flat out highp uint eye;
void main() {
    vec2 v = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(v * 2.0 - 1.0, 0.0, 1.0);
    eye = gl_ViewID_OVR;
}
)");
    attach(program, GL_FRAGMENT_SHADER, R"(#version 300 es
precision highp float;
precision highp int;
flat in highp uint eye;
layout(location = 0) out vec4 color;
void main() {
    uvec2 square = uvec2(gl_FragCoord.xy) >> 5u;
    float green = float((square.x ^ square.y) & 1u);
    color = vec4(eye == 0u ? 1.0 : 0.0, green, eye == 1u ? 1.0 : 0.0, 1.0);
}
)");
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[2048] = {};
        glGetProgramInfoLog(program, sizeof log, NULL, log);
        fprintf(stderr, "%s\n", log);
        fail(SHADER_ERROR, "link", glGetError());
    }
    glUseProgram(program);
    glDeleteProgram(program);
}

static int64_t ns() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) { perror("clock_gettime"); exit(TIMER_ERROR); }
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

static void draw() {
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFinish();
}

static int compare(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static int benchmark() {
    printf("api=gles bits=%zu renderer=%s version=%s\n",
           sizeof(void *)*8, glGetString(GL_RENDERER), glGetString(GL_VERSION));
    if (!extension("GL_OVR_multiview") || !extension("GL_OVR_multiview2"))
        fail(NO_MULTIVIEW, "GL_OVR_multiview2", glGetError());
    auto bind = (PFNGLFRAMEBUFFERTEXTUREMULTIVIEWOVRPROC)
        eglGetProcAddress("glFramebufferTextureMultiviewOVR");
    GLint views = 0;
    glGetIntegerv(GL_MAX_VIEWS_OVR, &views);
    if (!bind || views < 2) fail(NO_MULTIVIEW, "multiview entry point or view count", views);
    GLuint tex, fb[2];
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, side, side, 2);
    glGenFramebuffers(2, fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb[0]);
    bind(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 0, 2);
    checkFbo("multiview framebuffer");
    useCheckerboard();
    glViewport(0, 0, side, side);
    glDisable(GL_DITHER);
    glClearColor(0, 0, 0, 1);
    glCheck("setup");

    puts("mode=OVR_multiview2 format=RGBA8");
    printf("draw.extent=%dx%d layers=2 warmup=%d samples=%d\n",
           side, side, warmups, frames);
    for (int i = 0; i < warmups; ++i) draw();
    glCheck("warmup");
    // OVR_multiview does not define timer query results on this framebuffer.
    // Measure wall time including submission and waiting, never the readback.
    int64_t samples[frames], total = 0;
    for (int i = 0; i < frames; ++i) {
        int64_t begin = ns();
        draw();
        samples[i] = ns() - begin;
        if (samples[i] <= 0) fail(TIMER_ERROR, "monotonic clock", 0);
        total += samples[i];
    }
    glCheck("measured draws");

    // OVR_multiview prohibits glReadPixels from the multi-layer framebuffer.
    glBindFramebuffer(GL_FRAMEBUFFER, fb[1]);
    static uint8_t pixels[bytes];
    bool correct = true;
    for (int eye = 0; eye < 2; ++eye) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, eye);
        checkFbo("single-layer framebuffer");
        glReadPixels(0, 0, side, side, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glCheck("readback");
        Result r = check(pixels, eye);
        printf("eye.%d fnv1a=%08x mismatches=%u\n", eye, r.hash, r.bad);
        if (r.bad) correct = false;
    }
    if (!correct) return READBACK_ERROR;
    qsort(samples, frames, sizeof *samples, compare);
    const double median = (samples[frames/2-1] + samples[frames/2]) / 2e6;
    puts("stereo_readback=pass");
    printf("draw.wall_ms mean=%.3f min=%.3f median=%.3f p95=%.3f max=%.3f total=%.3f MPix/s=%.2f\n",
           total / (frames * 1e6), samples[0] / 1e6, median,
           samples[(frames * 95 - 1) / 100] / 1e6, samples[frames-1] / 1e6, total / 1e6,
           2.0 * side * side * frames * 1000 / total);
    return 0;
}

int main() {
    setvbuf(stdout, NULL, _IOLBF, 0);
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    const EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
    const EGLint size[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    const EGLint version[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLConfig config;
    EGLint count = 0;
    if (!eglInitialize(d, NULL, NULL) || !eglChooseConfig(d, attrs, &config, 1, &count) || !count)
        fail(EGL_ERROR, "EGL config", eglGetError());
    EGLSurface surface = eglCreatePbufferSurface(d, config, size);
    EGLContext context = eglCreateContext(d, config, EGL_NO_CONTEXT, version);
    if (!surface || !context || !eglMakeCurrent(d, surface, surface, context))
        fail(EGL_ERROR, "EGL pbuffer or context", eglGetError());
    int rc = benchmark();
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, context);
    eglDestroySurface(d, surface);
    eglTerminate(d);
    return rc;
}
