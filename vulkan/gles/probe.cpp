// API 25. Offscreen, no VrApi, window or system changes.
// Khronos registry: OVR_multiview, OVR_multiview2, QCOM_texture_foveated.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EGL_FAILED=1, NO_MULTIVIEW=2, NO_FOVEATION=3, GL_FAILED=4, BAD_SHADER=5, BAD_COLOR=6 };
static const int width = 1024;

static bool extension(const char *name) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (int i = 0; i < count; ++i) {
        const GLubyte *ext = glGetStringi(GL_EXTENSIONS, i);
        if (ext && !strcmp((const char *)ext, name)) return true;
    }
    return false;
}

static bool ok(const char *step) {
    GLenum error = glGetError();
    if (error) fprintf(stderr, "%s GL error=0x%x\n", step, error);
    return !error;
}

static bool complete(const char *step) {
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "%s FBO=0x%x\n", step, status);
    return ok(step) && status == GL_FRAMEBUFFER_COMPLETE;
}

static bool attach(GLuint program, GLenum type, const char *src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[1024] = {};
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "shader 0x%x: %s\n", type, log);
    } else glAttachShader(program, shader);
    glDeleteShader(shader);
    return compiled;
}

// View-dependent *varying* exercises multiview2. Blue carries one-pixel bars
// for a center vs periphery comparison independent of red/green eye identity.
static GLuint makeProgram() {
    GLuint p = glCreateProgram();
    if (!attach(p, GL_VERTEX_SHADER, R"(#version 300 es
#extension GL_OVR_multiview2 : require
layout(num_views=2) in;
flat out mediump vec2 eye;
out highp float u;
void main() {
    vec2 corner = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
    eye = gl_ViewID_OVR == 0u ? vec2(1.0,0.0) : vec2(0.0,1.0);
    u = corner.x;
})") || !attach(p, GL_FRAGMENT_SHADER, R"(#version 300 es
precision highp float;
flat in mediump vec2 eye;
in highp float u;
uniform float pixels;
out vec4 color;
void main() { color = vec4(eye, mod(floor(u * pixels), 2.0), 1.0); }
)")) return 0;
    glLinkProgram(p);
    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024] = {};
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "link: %s\n", log);
        return 0;
    }
    return p;
}

static int foveate(GLuint texture, bool subsampled) {
    auto set = (PFNGLTEXTUREFOVEATIONPARAMETERSQCOMPROC)eglGetProcAddress("glTextureFoveationParametersQCOM");
    if (!set) { fputs("Missing glTextureFoveationParametersQCOM\n", stderr); return NO_FOVEATION; }
    const GLenum target = GL_TEXTURE_2D_ARRAY;
    GLint methods = 0, points = 0;
    glGetTexParameteriv(target, GL_TEXTURE_FOVEATED_FEATURE_QUERY_QCOM, &methods);
    glGetTexParameteriv(target, GL_TEXTURE_FOVEATED_NUM_FOCAL_POINTS_QUERY_QCOM, &points);
    if (!ok("foveation query")) return GL_FAILED;
    printf("foveation.support=0x%x points_per_layer=%d\n", methods, points);
    if (!(methods & GL_FOVEATION_ENABLE_BIT_QCOM) || points < 1) return NO_FOVEATION;
    // GL_QCOM_texture_foveated_subsampled_layout: 0x4 excludes scaled-bin 0x2.
    if (subsampled && (!(methods & 0x4) || !extension("GL_QCOM_texture_foveated_subsampled_layout")))
        return NO_FOVEATION;
    const GLint requested = subsampled ? 0x5 : methods & (GL_FOVEATION_ENABLE_BIT_QCOM | GL_FOVEATION_SCALED_BIN_METHOD_BIT_QCOM);
    glTexParameteri(target, GL_TEXTURE_FOVEATED_FEATURE_BITS_QCOM, requested);
    glTexParameterf(target, GL_TEXTURE_FOVEATED_MIN_PIXEL_DENSITY_QCOM, 0.0625f);
    if (!ok("enable foveation")) return GL_FAILED;
    // Every default focal point would otherwise demand full quality everywhere.
    for (int eye = 0; eye < 2; ++eye)
        for (int point = 0; point < points; ++point)
            set(texture, eye, point, 0.f, 0.f, 4.f, 4.f, 2.f);
    GLint actual = 0;
    GLfloat density = 0;
    glGetTexParameteriv(target, GL_TEXTURE_FOVEATED_FEATURE_BITS_QCOM, &actual);
    glGetTexParameterfv(target, GL_TEXTURE_FOVEATED_MIN_PIXEL_DENSITY_QCOM, &density);
    if (!ok("focal points and state")) return GL_FAILED;
    printf("foveation.requested=0x%x actual=0x%x min_density=%.3f\n", requested, actual, density);
    return (actual & requested) == requested ? 0 : NO_FOVEATION;
}

static int transitions(const GLubyte row[][4], int start) {
    int count = 0;
    for (int i = start + 1; i < start + 64; ++i)
        if (abs(row[i][2] - row[i-1][2]) > 128) ++count;
    return count;
}

static int probe(bool foveated, bool msaa, bool subsampled) {
    printf("bits=%zu renderer=%s version=%s\n", 8 * sizeof(void *), glGetString(GL_RENDERER), glGetString(GL_VERSION));
    bool mv = extension("GL_OVR_multiview"), mv2 = extension("GL_OVR_multiview2");
    bool qcom = extension("GL_QCOM_texture_foveated");
    printf("OVR_multiview=%d OVR_multiview2=%d QCOM_texture_foveated=%d\n", mv, mv2, qcom);
    const bool multiSample = extension("GL_OVR_multiview_multisampled_render_to_texture");
    printf("OVR_multiview_multisampled_render_to_texture=%d QCOM_texture_foveated_subsampled_layout=%d QCOM_texture_foveated2=%d\n",
           multiSample, extension("GL_QCOM_texture_foveated_subsampled_layout"), extension("GL_QCOM_texture_foveated2"));
    if (!mv || !mv2 || (msaa && !multiSample)) return NO_MULTIVIEW;
    if (foveated && !qcom) return NO_FOVEATION;
    auto bindViews = (PFNGLFRAMEBUFFERTEXTUREMULTIVIEWOVRPROC)eglGetProcAddress("glFramebufferTextureMultiviewOVR");
    GLint views = 0;
    glGetIntegerv(GL_MAX_VIEWS_OVR, &views);
    printf("max_views=%d multiview_proc=%d\n", views, !!bindViews);
    if (!bindViews || views < 2) return NO_MULTIVIEW;
    GLuint tex, fb[2];
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, width, width, 2);
    if (!ok("allocate array")) return GL_FAILED;
    if (foveated) {
        int status = foveate(tex, subsampled);
        if (status) return status;
    }
    glGenFramebuffers(2, fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb[0]);
    if (msaa) {
        auto bindSamples = (PFNGLFRAMEBUFFERTEXTUREMULTISAMPLEMULTIVIEWOVRPROC)
            eglGetProcAddress("glFramebufferTextureMultisampleMultiviewOVR");
        if (!bindSamples) { fputs("Missing multiview MSAA entry point\n", stderr); return NO_MULTIVIEW; }
        bindSamples(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 4, 0, 2);
    } else bindViews(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 0, 2);
    if (!complete("multiview")) return GL_FAILED;
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    printf("samples=%d\n", samples);
    GLuint program = makeProgram();
    if (!program) return BAD_SHADER;
    glUseProgram(program);
    glUniform1f(glGetUniformLocation(program, "pixels"), width);
    glViewport(0, 0, width, width);
    glClear(GL_COLOR_BUFFER_BIT); // QCOM requires a full clear before rendering.
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (!ok("multiview draw")) return GL_FAILED;

    // OVR_multiview forbids ReadPixels from a multiview framebuffer.
    glBindFramebuffer(GL_FRAMEBUFFER, fb[1]);
    bool correct = true;
    for (int eye = 0; eye < 2; ++eye) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, eye);
        if (!complete("single-layer read")) return GL_FAILED;
        GLubyte corner[width][4] = {};
        glReadPixels(0, 64, width, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
        GLubyte row[width][4] = {};
        glReadPixels(0, width/2, width, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
        if (!ok("readback")) return GL_FAILED;
        const GLubyte *c = row[width/2];
        printf("layer=%d center_rgba=%u,%u,%u,%u center_edges=%d peripheral_edges=%d corner_edges=%d\n",
               eye, c[0], c[1], c[2], c[3], transitions(row, width/2-32), transitions(row, 32), transitions(corner, 32));
        if (c[eye] < 250 || c[1-eye] > 5 || c[3] < 250) correct = false;
    }
    printf("mode=%s stereo_readback=%s\n", foveated ? "foveated" : "baseline", correct ? "pass" : "fail");
    return correct ? 0 : BAD_COLOR;
}

int main(int argc, char **argv) {
    bool foveated = true, msaa = false, subsampled = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--multiview-only")) foveated = false;
        else if (!strcmp(argv[i], "--msaa")) msaa = true;
        else if (!strcmp(argv[i], "--subsampled")) subsampled = true;
        else {
            fputs("usage: gles-probe [--multiview-only | --subsampled] [--msaa]\n", stderr);
            return 64;
        }
    }
    if (!foveated && subsampled) return 64;
    setvbuf(stdout, NULL, _IOLBF, 0);
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    const EGLint config[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
                             EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    const EGLint pbuffer[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig c;
    EGLint n = 0;
    if (!eglInitialize(d, NULL, NULL) || !eglChooseConfig(d, config, &c, 1, &n) || n != 1) {
        fprintf(stderr, "EGL config unavailable: 0x%x\n", eglGetError());
        return EGL_FAILED;
    }
    EGLSurface s = eglCreatePbufferSurface(d, c, pbuffer);
    EGLContext ctx = eglCreateContext(d, c, EGL_NO_CONTEXT, version);
    if (!s || !ctx || !eglMakeCurrent(d, s, s, ctx)) {
        fprintf(stderr, "EGL ES3 pbuffer unavailable: 0x%x\n", eglGetError());
        return EGL_FAILED;
    }
    int result = probe(foveated, msaa, subsampled);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, ctx); // Releases the context's GL resources on every path.
    eglDestroySurface(d, s);
    eglTerminate(d);
    return result;
}
