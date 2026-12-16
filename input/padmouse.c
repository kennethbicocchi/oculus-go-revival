#include "pad.h"

#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopped;

static void stop(int signal_number) {
    (void)signal_number;
    stopped = 1;
}

static void fail(const char *message) {
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static void system_error(const char *message) {
    perror(message);
    exit(1);
}

static int64_t milliseconds(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) system_error("clock_gettime");
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool check_dump(const char *command, bool (*check)(FILE *, const char *),
                       const char *target) {
    FILE *fp = popen(command, "r");
    if (!fp) system_error("popen");
    bool match = check(fp, target);
    return pclose(fp) == 0 && match;
}

static void check_focus(const char *package) {
    if (!check_dump("/system/bin/dumpsys -t 1 window windows", focused, package))
        fail("No matching 2D window in mCurrentFocus. Stopping.");
}

// Use the legacy uinput ABI available on the Go's 3.18 kernel. Closing the
// last fd destroys the device even on errors, focus loss or process death.
static int create_mouse(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0) system_error("open /dev/uinput");
    struct uinput_user_dev mouse = {.id = {.bustype = BUS_VIRTUAL, .version = 1}};
    snprintf(mouse.name, sizeof mouse.name, "Go touchpad mouse %d", getpid());
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) || ioctl(fd, UI_SET_KEYBIT, BTN_LEFT) ||
        ioctl(fd, UI_SET_EVBIT, EV_REL) || ioctl(fd, UI_SET_RELBIT, REL_X) ||
        ioctl(fd, UI_SET_RELBIT, REL_Y) || ioctl(fd, UI_SET_RELBIT, REL_WHEEL) ||
        write(fd, &mouse, sizeof mouse) != sizeof mouse || ioctl(fd, UI_DEV_CREATE))
        system_error("create uinput mouse");

    // Wait for InputReader to classify the new device before the first frame.
    for (int i = 0; i < 5 && !stopped; ++i) {
        usleep(100000);
        if (check_dump("/system/bin/dumpsys -t 1 input", mouse_registered, mouse.name)) {
            fprintf(stderr, "%s registered as SOURCE_MOUSE\n", mouse.name);
            return fd;
        }
    }
    fail("Mouse absent from dumpsys input or missing SOURCE_MOUSE.");
    return -1;
}

static void send_mouse(int fd, struct change c) {
    struct input_event events[5];
    int n = 0;
    if (c.dx) events[n++] = (struct input_event){.type = EV_REL, .code = REL_X, .value = c.dx};
    if (c.dy) events[n++] = (struct input_event){.type = EV_REL, .code = REL_Y, .value = c.dy};
    if (c.wheel) events[n++] = (struct input_event){.type = EV_REL, .code = REL_WHEEL, .value = c.wheel};
    if (c.button_changed)
        events[n++] = (struct input_event){.type = EV_KEY, .code = BTN_LEFT, .value = c.pressed};
    events[n++] = (struct input_event){.type = EV_SYN, .code = SYN_REPORT};
    size_t size = n * sizeof *events;
    if (write(fd, events, size) != (ssize_t)size) system_error("write mouse");
}

static void exercise(void) {
    const char *target = "org.gorevival.inputcheck";
    const struct change steps[] = {
        {.dx = 20}, {.dy = 20}, {.wheel = 1},
        {.button_changed = true, .pressed = true}, {.button_changed = true}
    };
    check_focus(target);
    int fd = create_mouse();
    for (size_t i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        check_focus(target);
        if (stopped) break;
        send_mouse(fd, steps[i]);
        usleep(100000);
    }
    close(fd);
}

static void run(int hid, enum model model, bool bluetooth, int mouse,
                const char *package, bool detach) {
    struct pointer pointer = {0};
    int64_t last_valid = milliseconds(), next_check = 0;
    bool first = true, seen = false;
    struct pollfd p = {.fd = hid, .events = POLLIN};
    while (!stopped) {
        int ready = poll(&p, 1, 200);
        if (stopped) break;
        if (ready < 0) system_error("poll hidraw");
        if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) fail("Controller disconnected.");
        int64_t now = milliseconds();
        if (now - last_valid >= (seen ? 1000 : 5000))
            fail("No valid full reports. For Bluetooth check --enhanced, report ID, length and CRC.");
        if (!ready) continue;

        uint8_t packet[128];
        ssize_t count = read(hid, packet, sizeof packet);
        if (count < 0) system_error("read hidraw");
        if (!count) fail("End of input.");
        if (first) {
            fprintf(stderr, "First HID report 0x%02x (%zd bytes)\n", packet[0], count);
            first = false;
        }
        struct sample sample;
        if (!decode(model, bluetooth, packet, count, &sample)) continue;
        if (!seen && detach) {
            check_focus(package);
            fprintf(stderr, "Receiving full reports. Detaching until disconnect or focus loss.\n");
            if (daemon(0, 0)) system_error("daemon");
        } else if (!seen) {
            fprintf(stderr, "Receiving full touchpad reports. Ctrl+C to stop.\n");
        }
        seen = true;
        last_valid = now;
        struct change c = track(&pointer, &sample);
        bool changed = c.dx || c.dy || c.wheel || c.button_changed;
        if (mouse < 0) {
            if (changed)
                printf("dx=%d dy=%d wheel=%d left=%d\n", c.dx, c.dy, c.wheel, c.pressed);
            continue;
        }

        // Check both button edges, the first motion after idle and at least
        // every 150 ms during a gesture. Don't poll WindowManager when idle.
        if ((changed || c.pressed) && (now >= next_check || c.button_changed)) {
            check_focus(package);
            next_check = now + 150;
        }
        if (changed && !stopped) send_mouse(mouse, c);
    }
}

int main(int argc, char **argv) {
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc == 2 && !strcmp(argv[1], "--check")) {
        close(create_mouse());
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--exercise")) {
        exercise();
        return 0;
    }
    bool detach = argc > 1 && !strcmp(argv[argc - 1], "--detach");
    if (detach) --argc;
    bool enhanced = argc > 1 && !strcmp(argv[argc - 1], "--enhanced");
    if (enhanced) --argc;
    bool mouse = argc == 4 && !strcmp(argv[1], "--mouse");
    bool probe = !detach && argc == 3 && !strcmp(argv[1], "--probe");
    if (!mouse && !probe)
        fail("Usage: padmouse --check | --exercise | --probe /dev/hidrawN [--enhanced] | "
             "--mouse PACKAGE /dev/hidrawN [--enhanced] [--detach]");

    const char *path = argv[argc - 1];
    if (strncmp(path, "/dev/hidraw", 11) || !path[11] ||
        strspn(path + 11, "0123456789") != strlen(path + 11))
        fail("Expected /dev/hidraw followed by a device number.");
    int hid = open(path, (enhanced ? O_RDWR : O_RDONLY) | O_NOFOLLOW | O_CLOEXEC);
    if (hid < 0) system_error(path);
    struct hidraw_devinfo info = {0};
    if (ioctl(hid, HIDIOCGRAWINFO, &info)) system_error("HIDIOCGRAWINFO");
    fprintf(stderr, "HID %04x:%04x bus %04x\n",
            (uint16_t)info.vendor, (uint16_t)info.product, info.bustype);
    enum model model = identify(info.vendor, info.product);
    bool bluetooth = info.bustype == BUS_BLUETOOTH;
    if (!model || (!bluetooth && info.bustype != BUS_USB))
        fail("Expected a Sony DualShock 4 or DualSense via USB or Bluetooth.");
    if (enhanced && !bluetooth) fail("--enhanced is for Bluetooth only.");

    const char *package = mouse ? argv[2] : NULL;
    if (mouse) check_focus(package);
    int output = mouse ? create_mouse() : -1;
    if (enhanced) {
        uint8_t packet[BT_SIZE];
        enhance(model, packet);
        fprintf(stderr, "Requesting full reports. Reconnect to restore simple mode.\n");
        if (write(hid, packet, sizeof packet) != sizeof packet) system_error("write hidraw");
    }
    run(hid, model, bluetooth, output, package, detach);
    if (mouse) close(output);
    close(hid);
    return 0;
}
