// Included only by the packed Java host test, on its single XR thread.
// The producer and consumer share a context here. Chromium additionally
// needs mailbox synchronization and a cross-process producer endpoint.
struct FramePipe {
    JNIEnv *env;
    jobject java;
    jfloatArray transform;
    jmethodID latch, closeJava;
    GLuint texture, shader;
    GLint matrix;
    int width, height;
    EGLDisplay display;
    EGLContext context;
    EGLSurface window, original;
    unsigned latched;

    bool failed() {
        if (!env->ExceptionCheck()) return false;
        env->ExceptionDescribe();
        env->ExceptionClear();
        return true;
    }

    bool open(JNIEnv *jni, EGLConfig config, int w, int h) {
        env = jni;
        width = w;
        height = h;
        display = eglGetCurrentDisplay();
        original = eglGetCurrentSurface(EGL_DRAW);
        context = eglGetCurrentContext();

        const char* vertexSource = R"(#version 300 es
uniform mat4 matrix;
out vec2 uv;
void main() {
    vec2 pos = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = (matrix * vec4(pos, 0.0, 1.0)).xy;
    gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
})";
        const char* pixelSource = R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;
uniform highp samplerExternalOES src;
in vec2 uv;
out vec4 color;
void main() { color = texture(src, uv); })";
        shader = glCreateProgram();
        if (!attach(shader, GL_VERTEX_SHADER, vertexSource) ||
            !attach(shader, GL_FRAGMENT_SHADER, pixelSource)) return false;
        glLinkProgram(shader);
        GLint linked = 0;
        glGetProgramiv(shader, GL_LINK_STATUS, &linked);
        if (!linked) return false;
        matrix = glGetUniformLocation(shader, "matrix");
        glActiveTexture(GL_TEXTURE0);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        jclass cls = env->FindClass("org/chromium/components/webxr/FramePipe");
        if (failed() || !cls) return false;
        jmethodID init = env->GetMethodID(cls, "<init>", "(III)V");
        if (failed() || !init) return false;
        jmethodID surface = env->GetMethodID(cls, "producer", "()Landroid/view/Surface;");
        if (failed() || !surface) return false;
        latch = env->GetMethodID(cls, "latch", "([F)Z");
        if (failed() || !latch) return false;
        closeJava = env->GetMethodID(cls, "close", "()V");
        if (failed() || !closeJava) return false;
        // All JNI calls occur within the same render() native call.
        transform = env->NewFloatArray(16);
        if (failed() || !transform) return false;
        java = env->NewObject(cls, init, jint(texture), jint(w), jint(h));
        if (failed() || !java) return false;
        jobject s = env->CallObjectMethod(java, surface);
        if (failed() || !s) return false;
        ANativeWindow *producer = ANativeWindow_fromSurface(env, s);
        if (failed() || !producer) return false;
        window = eglCreateWindowSurface(display, config, producer, nullptr);
        ANativeWindow_release(producer);
        LOG("SurfaceTexture producer %dx%d", width, height);
        return window && glGetError() == GL_NO_ERROR;
    }

    bool start() {
        if (!eglMakeCurrent(display, window, window, context)) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }

    bool copy(GLuint fbo) {
        bool swapped = eglSwapBuffers(display, window);
        if (!eglMakeCurrent(display, original, original, context) || !swapped) return false;
        glActiveTexture(GL_TEXTURE0);
        bool received = env->CallBooleanMethod(java, latch, transform);
        if (failed() || !received) return false;
        float m[16];
        env->GetFloatArrayRegion(transform, 0, 16, m);
        if (failed()) return false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, width, height);
        glUseProgram(shader);
        glUniformMatrix4fv(matrix, 1, GL_FALSE, m);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (!latched) LOG("OES UV scale=%.2f,%.2f offset=%.2f,%.2f", m[0],m[5],m[12],m[13]);
        ++latched;
        return true;
    }

    void close() {
        if (window) eglDestroySurface(display, window);
        if (java) {
            env->CallVoidMethod(java, closeJava);
            failed();
        }
        if (texture) glDeleteTextures(1, &texture);
        if (shader) glDeleteProgram(shader);
        LOG("SurfaceTexture frames latched=%u", latched);
        *this = {};
    }
};
static FramePipe pipeTest{};
