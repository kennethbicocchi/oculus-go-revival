// Standalone player. All VrApi calls, playback requests and input run on the glue thread.
#include <android_native_app_glue.h>
#include <android/keycodes.h>
#include <algorithm>
#include <unistd.h>
#include "screen.h"
#include "layout.h"
#include "cadence.h"
#include "point.h"
#include "VrApi_Input.h"

namespace {
const char* const labels[] = {"Mono", "Half SBS", "Full SBS", "Half top/bottom",
                              "Full top/bottom", "360", "360 top/bottom", "180 SBS", "Auto"};
static_assert(sizeof(labels)/sizeof(labels[0]) == Count);

ovrLayerCylinder2 Film(ovrTextureSwapChain* video, Layout mode, bool reverse, int w, int h,
                       const ScreenParams& sp, float yaw, const ovrTracking2& tracking) {
    auto size = eyeCrop(mode, 0, w, h);
    auto layer = BuildScreenLayer(video, size.width, size.height, sp, yaw, tracking);
    for (int eye = 0; eye < 2; ++eye) {
        auto& t = layer.Textures[eye];
        auto rect = eyeCrop(mode, reverse ? 1-eye : eye, w, h);
        t.TextureMatrix.M[0][0] *= rect.w;
        t.TextureMatrix.M[0][2] = t.TextureMatrix.M[0][2] * rect.w + rect.x;
        t.TextureMatrix.M[1][1] *= rect.h;
        t.TextureMatrix.M[1][2] = t.TextureMatrix.M[1][2] * rect.h + rect.y;
        t.TextureRect = {rect.x, rect.y, rect.w, rect.h};
    }
    return layer;
}

struct Cinema {
    android_app* app;
    ovrJava java{};
    Egl egl;
    ovrMobile* vr = nullptr;
    OsdPanel panel;
    ovrTextureSwapChain* video = nullptr;
    std::vector<std::string> names;
    ScreenParams screen;
    jmethodID prepare, movieSize, attach, control, release, status;
    int selected = 0, width = 0, height = 0;
    bool resumed = false, center = true, loading = false;
    float yaw = 0;
    uint32_t previous = 0;
    Target target = Target::None;
    bool tracked = false;
    long long frame = 0, reportRate = 0;
    int rate = 60;
    void applyRate() {
        auto result = vrapi_SetDisplayRefreshRate(vr, float(rate));
        LOGI("Cinema refresh request=%d result=%d", rate, result);
        reportRate = frame + 60;
    }
    MovieFormat format;
    double hideAt = 0;
    int previousX = 0, previousY = 0;

    bool error() {
        if (!java.Env->ExceptionCheck()) return false;
        java.Env->ExceptionDescribe();
        java.Env->ExceptionClear();
        return true;
    }

    void menu(std::string title = "Go Cinema") {
        hideAt = 0;
        if (names.empty()) {
            panel.SetText("Go Cinema\nNo films yet\nCopy a movie to the app's Movies folder\nthen reopen Go Cinema.");
            return;
        }
        std::string text = title + "   " + std::to_string(selected+1) + "/" + std::to_string(names.size());
        if (tracked) {
            auto row = [&](Target t) { return target == t ? "\n▸" : "\n"; };
            text += row(Target::Film) + std::string("Next   •   ") + names[selected];
            text += row(Target::Play) + std::string("Play");
            text += row(Target::Format) + std::string("Format   •   ") + labels[format.choice];
            panel.SetText(text + "\nAim and pull trigger");
            return;
        }
        for (int i = std::max(0, selected-1); i <= std::min((int)names.size()-1, selected+1); ++i)
            text += (i == selected ? "\n▸" : "\n") + names[i];
        panel.SetText(text + "\n" + labels[format.choice] + "\n↑↓ Film    ←→ Format\nPlay   A / Trigger / Vol +\nVol −   Next film\nHold Vol −   Format");
    }

    void init() {
        auto* e = java.Env;
        auto activity = java.ActivityObject;
        panel.Create(e, activity);
        auto cls = e->GetObjectClass(activity);
        prepare = e->GetMethodID(cls, "prepareMovie", "(I)Z");
        movieSize = e->GetMethodID(cls, "movieSize", "()[I");
        attach = e->GetMethodID(cls, "attachMovie", "(Landroid/view/Surface;)V");
        control = e->GetMethodID(cls, "controlMovie", "(I)V");
        release = e->GetMethodID(cls, "releaseMovie", "()V");
        status = e->GetMethodID(cls, "movieStatus", "()I");
        e->DeleteLocalRef(cls);
    }

    void refresh() {
        if (loading || video) return;
        auto* e = java.Env;
        auto activity = java.ActivityObject;
        auto cls = e->GetObjectClass(activity);
        std::string current = names.empty() ? "" : names[selected];
        names.clear();
        auto list = e->GetMethodID(cls, "listMovies", "()[Ljava/lang/String;");
        auto files = (jobjectArray)e->CallObjectMethod(activity, list);
        if (!error() && files) {
            for (int i = 0; i < e->GetArrayLength(files); ++i) {
                auto name = (jstring)e->GetObjectArrayElement(files, i);
                auto chars = e->GetStringUTFChars(name, nullptr);
                names.emplace_back(chars);
                e->ReleaseStringUTFChars(name, chars);
                e->DeleteLocalRef(name);
            }
            e->DeleteLocalRef(files);
        }
        e->DeleteLocalRef(cls);
        if (selected >= (int)names.size()) selected = 0;
        if (names.empty() || current != names[selected]) format = {};
        menu();
    }

    void stop() {
        java.Env->CallVoidMethod(java.ActivityObject, release);
        error();
        loading = false;
        if (vr && video) {
            // Wait until the compositor has consumed the last video layer.
            auto black = vrapi_DefaultLayerBlackProjection2();
            const ovrLayerHeader2* layer = &black.Header;
            ovrSubmitFrameDescription2 desc{};
            desc.Flags = VRAPI_FRAME_FLAG_FLUSH;
            desc.SwapInterval = 1;
            desc.FrameIndex = ++frame;
            desc.DisplayTime = vrapi_GetPredictedDisplayTime(vr, frame);
            desc.LayerCount = 1;
            desc.Layers = &layer;
            vrapi_SubmitFrame2(vr, &desc);
        }
        if (video) vrapi_DestroyTextureSwapChain(video);
        video = nullptr;
    }

    void play() {
        if (names.empty()) { refresh(); return; }
        if (!vr) return;
        loading = java.Env->CallBooleanMethod(java.ActivityObject, prepare, selected);
        if (error() || !loading) { stop(); menu("Cannot open film"); return; }
        panel.SetText("Opening film…");
    }

    void checkReady() {
        auto* e = java.Env;
        auto dims = (jintArray)e->CallObjectMethod(java.ActivityObject, movieSize);
        if (error()) { stop(); menu("Cannot decode film"); return; }
        if (!dims) return;
        loading = false;
        if (e->GetArrayLength(dims) != 4) {
            e->DeleteLocalRef(dims);
            stop(); menu("Unsupported movie"); return;
        }
        jint size[4];
        e->GetIntArrayRegion(dims, 0, 4, size);
        e->DeleteLocalRef(dims);
        width = size[0]; height = size[1];
        format.detect(size[3]);
        video = vrapi_CreateAndroidSurfaceSwapChain(width, height);
        if (!video) { stop(); menu("Cannot create surface"); return; }
        rate = refreshHz(size[2]);
        applyRate();
        e->CallVoidMethod(java.ActivityObject, attach, vrapi_GetTextureSwapChainAndroidSurface(video));
        if (error()) { stop(); menu("Playback failed"); return; }
        LOGI("Cinema started %dx%d fps=%.3f layout=%s auto=%d rightFirst=%d", width, height,
             size[2] / 1000.0, labels[format.current()], format.choice == Auto, format.reverse());
        center = true;
        panel.SetText("");
    }

    void key(int code) {
        if (loading && code != AKEYCODE_BACK && code != AKEYCODE_BUTTON_B && code != AKEYCODE_ESCAPE)
            return;
        int action = 0;
        switch (code) {
            case AKEYCODE_BACK: case AKEYCODE_BUTTON_B: case AKEYCODE_ESCAPE:
                if (video || loading) { stop(); menu(); } else ANativeActivity_finish(app->activity);
                return;
            case AKEYCODE_DPAD_UP: case AKEYCODE_DPAD_DOWN:
                if (video) { center = true; return; }
                if (!names.empty()) {
                    int n = (int)names.size();
                    if (n > 1) format = {};
                    selected = (selected + (code == AKEYCODE_DPAD_UP ? n-1 : 1)) % n;
                    menu();
                }
                return;
            case AKEYCODE_DPAD_LEFT: case AKEYCODE_DPAD_RIGHT:
                if (video) { action = code == AKEYCODE_DPAD_LEFT ? -10000 : 10000; break; }
                format.cycle(code == AKEYCODE_DPAD_LEFT ? -1 : 1);
                menu();
                return;
            case AKEYCODE_M: case AKEYCODE_BUTTON_X:
                format.cycle(1);
                if (!video) menu();
                else { panel.SetText(labels[format.choice]); hideAt = NowSeconds()+1; }
                return;
            case AKEYCODE_ENTER: case AKEYCODE_DPAD_CENTER: case AKEYCODE_SPACE:
            case AKEYCODE_BUTTON_A: case AKEYCODE_MEDIA_PLAY_PAUSE:
                if (!video) { play(); return; }
                break;
            default: return;
        }
        java.Env->CallVoidMethod(java.ActivityObject, control, action);
        if (error()) { stop(); menu("Playback failed"); }
    }

    void remote() {
        uint32_t down = 0;
        bool aiming = false;
        Target next = Target::None;
        ovrInputCapabilityHeader caps{};
        for (int i = 0; vrapi_EnumerateInputDevices(vr, i, &caps) >= 0; ++i) {
            if (caps.Type != ovrControllerType_TrackedRemote) continue;
            ovrInputStateTrackedRemote state{};
            state.Header.ControllerType = caps.Type;
            if (vrapi_GetCurrentInputState(vr, caps.DeviceID, &state.Header) < 0) continue;
            down |= state.Buttons;
            if (video || loading || aiming) continue;
            ovrTracking hand{};
            if (vrapi_GetInputTrackingState(vr, caps.DeviceID, 0.0, &hand) < 0 ||
                !(hand.Status & VRAPI_TRACKING_STATUS_ORIENTATION_TRACKED)) continue;
            auto head = vrapi_GetPredictedTracking2(vr, vrapi_GetTimeInSeconds());
            auto h = ovrMatrix4f_CreateFromQuaternion(&head.HeadPose.Pose.Orientation);
            auto inv = ovrMatrix4f_Transpose(&h);
            auto r = ovrMatrix4f_CreateFromQuaternion(&hand.HeadPose.Pose.Orientation);
            auto m = ovrMatrix4f_Multiply(&inv, &r);
            next = pointAtMenu(-m.M[0][2], -m.M[1][2], -m.M[2][2]);
            aiming = true;
        }
        if (aiming != tracked || target != next) {
            tracked = aiming;
            target = next;
            if (!loading && !video) menu();
        }
        uint32_t pressed = down & ~previous;
        previous = down;
        if (pressed & ovrButton_Back) key(AKEYCODE_BACK);
        else if (pressed & (ovrButton_A | ovrButton_Trigger)) {
            if (!tracked || target == Target::Play) key(AKEYCODE_BUTTON_A);
            else if (target == Target::Film) key(AKEYCODE_DPAD_DOWN);
            else if (target == Target::Format) key(AKEYCODE_M);
        }
        else if (pressed & ovrButton_Enter) key(video ? AKEYCODE_M : AKEYCODE_DPAD_DOWN);
    }

    void mode() {
        if (resumed && app->window && !app->destroyRequested) {
            if (vr) return;
            auto p = vrapi_DefaultModeParms(&java);
            p.Flags &= ~VRAPI_MODE_FLAG_RESET_WINDOW_FULLSCREEN;
            p.Flags |= VRAPI_MODE_FLAG_NATIVE_WINDOW;
            p.Display = (size_t)egl.display;
            p.WindowSurface = (size_t)app->window;
            p.ShareContext = (size_t)egl.context;
            vr = vrapi_EnterVrMode(&p);
            if (!vr) { LOGE("Cinema: failed to enter VR"); ANativeActivity_finish(app->activity); }
            else {
                applyRate();
                if (video) hideAt = NowSeconds()+2;
            }
        } else leave();
    }

    void leave() {
        if (vr) {
            if (video) {
                java.Env->CallVoidMethod(java.ActivityObject, control, 1);
                error();
                panel.SetText("Paused   •   Trigger or A to continue");
                hideAt = NowSeconds()+2;
            }
            vrapi_LeaveVrMode(vr);
            vr = nullptr;
        }
    }

    void draw() {
        if (reportRate && frame >= reportRate) {
            LOGI("Cinema observed refresh=%.2f", vrapi_GetSystemPropertyFloat(&java, VRAPI_SYS_PROP_DISPLAY_REFRESH_RATE));
            reportRate = 0;
        }
        remote();
        if (loading) checkReady();
        if (video && frame % 15 == 0) {
            int result = java.Env->CallIntMethod(java.ActivityObject, status);
            if (error()) result = -1;
            if (result) { stop(); menu(result > 0 ? "Go Cinema" : "Playback failed"); }
        }
        if (hideAt && NowSeconds() >= hideAt) { panel.SetText(""); hideAt = 0; }
        const double time = vrapi_GetPredictedDisplayTime(vr, ++frame);
        auto pose = vrapi_GetPredictedTracking2(vr, time);
        if (center) {
            float degrees, roll;
            QuatToEuler(pose.HeadPose.Pose.Orientation, &degrees, &screen.pitchDeg, &roll);
            yaw = degrees * VRAPI_PI / 180;
            center = false;
        }
        auto black = vrapi_DefaultLayerBlackProjection2();
        ovrLayerCylinder2 film, hud;
        ovrLayerEquirect2 sphere;
        const ovrLayerHeader2* layers[] = {&black.Header, nullptr, nullptr};
        int count = 1;
        const Layout layout = format.current();
        if (video && layout >= Sphere) {
            sphere = BuildEquirectLayer(video, yaw, layout == Sphere ? 1 : layout == SphereTb ? 2 : 4);
            layers[count++] = &sphere.Header;
        } else if (video) {
            film = Film(video, layout, format.reverse(), width, height, screen, yaw, pose);
            layers[count++] = &film.Header;
        }
        panel.Update(java.Env);
        if (panel.visible) { hud = panel.BuildLayer(); layers[count++] = &hud.Header; }
        ovrSubmitFrameDescription2 desc{};
        desc.SwapInterval = 1;
        desc.FrameIndex = frame;
        desc.DisplayTime = time;
        desc.LayerCount = count;
        desc.Layers = layers;
        vrapi_SubmitFrame2(vr, &desc);
    }
};

int32_t input(android_app* a, AInputEvent* event) {
    auto& c = *static_cast<Cinema*>(a->userData);
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY) {
        const auto code = AKeyEvent_getKeyCode(event);
        if (code == AKEYCODE_VOLUME_UP || code == AKEYCODE_VOLUME_DOWN) {
            if (c.video || c.loading || c.names.empty()) return 0;
            if (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_UP &&
                !(AKeyEvent_getFlags(event) & AKEY_EVENT_FLAG_CANCELED)) {
                const auto held = AKeyEvent_getEventTime(event) - AKeyEvent_getDownTime(event);
                if (code == AKEYCODE_VOLUME_UP) c.key(AKEYCODE_ENTER);
                else c.key(held >= 450000000 ? AKEYCODE_DPAD_RIGHT : AKEYCODE_DPAD_DOWN);
            }
            return 1;
        }
        if (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN && !AKeyEvent_getRepeatCount(event))
            c.key(code);
        return 1;
    }
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION &&
        (AInputEvent_getSource(event) & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        int x = (int)AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_X, 0);
        int y = (int)AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_Y, 0);
        if (x && x != c.previousX) c.key(x < 0 ? AKEYCODE_DPAD_LEFT : AKEYCODE_DPAD_RIGHT);
        if (y && y != c.previousY) c.key(y < 0 ? AKEYCODE_DPAD_UP : AKEYCODE_DPAD_DOWN);
        c.previousX = x; c.previousY = y;
        return 1;
    }
    return 0;
}
} // namespace

void android_main(android_app* app) {
    Cinema c{};
    c.app = app;
    c.java.Vm = app->activity->vm;
    c.java.Vm->AttachCurrentThread(&c.java.Env, nullptr);
    c.java.ActivityObject = app->activity->clazz;
    auto init = vrapi_DefaultInitParms(&c.java);
    bool initialized = vrapi_Initialize(&init) == VRAPI_INITIALIZE_SUCCESS;
    if (!initialized || !c.egl.Create()) {
        LOGE("Cinema initialization failed");
        ANativeActivity_finish(app->activity);
    } else {
        c.init();
        app->userData = &c;
        app->onInputEvent = input;
        app->onAppCmd = [](android_app* a, int32_t cmd) {
            auto& cinema = *static_cast<Cinema*>(a->userData);
            if (cmd == APP_CMD_RESUME) {
                cinema.resumed = true;
                cinema.refresh();
            }
            if (cmd == APP_CMD_PAUSE) cinema.resumed = false;
            if (cmd == APP_CMD_TERM_WINDOW || cmd == APP_CMD_PAUSE || cmd == APP_CMD_DESTROY)
                cinema.leave();
        };
    }
    while (!app->destroyRequested) {
        android_poll_source* source = nullptr;
        int events;
        if (ALooper_pollOnce(c.vr ? 0 : -1, nullptr, &events, (void**)&source) >= 0 && source) {
            source->process(app, source);
            if (app->userData) c.mode();
        }
        if (c.vr) c.draw();
    }
    c.leave();
    if (app->userData) c.stop();
    if (c.panel.chain) vrapi_DestroyTextureSwapChain(c.panel.chain);
    if (c.panel.buffer) c.java.Env->DeleteGlobalRef(c.panel.buffer);
    if (c.panel.activityClass) c.java.Env->DeleteGlobalRef(c.panel.activityClass);
    c.egl.Destroy();
    if (initialized) vrapi_Shutdown();
    c.java.Vm->DetachCurrentThread();
}
