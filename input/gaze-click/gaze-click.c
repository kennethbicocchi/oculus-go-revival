// Oculus Go Android 7.1.1. The shell draws and aims the dot. This tool
// supplies one gamepad A pulse per physical headset Volume Down press.
#include "policy.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopped;

static void stop(int sig) {
    (void)sig;
    stopped = 1;
}

static void fail(const char *where) {
    perror(where);
    exit(1);
}

static int64_t milliseconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) fail("clock_gettime");
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool focused(void) {
    FILE *dump = popen("/system/bin/dumpsys -t 1 window windows", "r");
    if (!dump) fail("dumpsys");
    bool match = shell_focused(dump);
    if (pclose(dump) != 0 || !match) {
        fprintf(stderr, "VR Shell MainActivity does not have focus. Stopping.\n");
        return false;
    }
    return !stopped;
}

static bool volume_down(const unsigned char *bits) {
    return (bits[KEY_VOLUMEDOWN / 8] & (1u << (KEY_VOLUMEDOWN % 8))) != 0;
}

static int headset_keys(bool *held) {
    // Other nodes, including the headset jack, can also advertise Volume Down.
    DIR *dir = opendir("/dev/input");
    if (!dir) fail("/dev/input");
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (strncmp(entry->d_name, "event", 5)) continue;
        int fd = openat(dirfd(dir), entry->d_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) continue;
        char name[128] = {0};
        unsigned char keys[KEY_MAX / 8 + 1] = {0};
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 &&
            !strcmp(name, "qpnp_pon") &&
            ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 && volume_down(keys)) {
            fprintf(stderr, "Reading %s from /dev/input/%s\n", name, entry->d_name);
            if (ioctl(fd, EVIOCGKEY(sizeof keys), keys) < 0) fail("EVIOCGKEY");
            *held = volume_down(keys);
            closedir(dir);
            return fd;
        }
        close(fd);
    }
    closedir(dir);
    fprintf(stderr, "Cannot read the Go's qpnp_pon volume button. Check getevent -pl and permissions.\n");
    exit(1);
}

static int create_gamepad(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0) fail("/dev/uinput");
    struct uinput_user_dev device = {
        .name = "Go gaze click", .id = {.bustype = BUS_USB, .version = 1}
    };
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY)) fail("UI_SET_EVBIT");
    for (int code = BTN_GAMEPAD; code <= BTN_THUMBR; ++code)
        if (ioctl(fd, UI_SET_KEYBIT, code)) fail("UI_SET_KEYBIT");
    if (write(fd, &device, sizeof device) != sizeof device || ioctl(fd, UI_DEV_CREATE))
        fail("create uinput gamepad");
    sleep(1); // Let Android discover it before accepting a physical key.
    return fd;
}

static bool button(int fd, int down) {
    if (!focused()) return false;
    const struct input_event frame[] = {
        {.type = EV_KEY, .code = BTN_A, .value = down},
        {.type = EV_SYN, .code = SYN_REPORT}
    };
    if (write(fd, frame, sizeof frame) != sizeof frame) fail("write gamepad");
    return true;
}

int main(int argc, char **argv) {
    bool check = argc == 2 && !strcmp(argv[1], "--check");
    bool detach = argc == 3 && !strcmp(argv[2], "--detach");
    if (!check && !((argc == 2 || detach) && !strcmp(argv[1], "--run"))) {
        fprintf(stderr, "Usage: gaze-click --check | --run [--detach]\n");
        return 2;
    }
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    if (!focused()) return 1;
    int pad = create_gamepad();
    bool held;
    int keys = headset_keys(&held);
    if (!focused()) return 1;
    if (check) {
        fprintf(stderr, "Focus, button source and uinput creation OK. No clicks sent.\n");
        return 0;
    }
    fprintf(stderr, "Aim the white dot, then press Volume Down. Normal volume control remains active.\n");
    if (detach && daemon(0, 0)) fail("daemon");

    struct pollfd source = {.fd = keys, .events = POLLIN};
    int64_t next_check = milliseconds() + 500;
    while (!stopped) {
        int64_t remaining = next_check - milliseconds();
        if (remaining <= 0) {
            if (!focused()) break;
            next_check = milliseconds() + 500;
            continue;
        }
        int ready = poll(&source, 1, (int)remaining);
        if (stopped) break;
        if (ready < 0) fail("poll headset keys");
        if (!ready) continue;
        if (source.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        struct input_event e;
        if (read(keys, &e, sizeof e) != sizeof e) fail("read headset key");
        if (e.type == EV_SYN && e.code == SYN_DROPPED) break;
        if (e.type != EV_KEY || e.code != KEY_VOLUMEDOWN || !new_press(&held, e.value)) continue;
        if (!button(pad, 1)) break;
        usleep(100000);
        if (!button(pad, 0)) break;
    }
    // Closing uinput unregisters the device, including on focus loss mid-pulse.
    close(pad);
    close(keys);
    return 0;
}
