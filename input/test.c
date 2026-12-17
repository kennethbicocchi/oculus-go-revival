#include "gamepad.h"

#include <stdlib.h>

#include <assert.h>
#include <string.h>

static void test_reports(void) {
    assert(identify(0x054c, 0x05c4) == DS4);
    assert(identify(0x054c, 0x09cc) == DS4);
    assert(identify(0x054c, 0x0ce6) == DUALSENSE);
    assert(identify(0x054c, 0x1234) == UNKNOWN);
    assert(identify(0xabcd, 0x0ce6) == UNKNOWN);

    // Independent fixtures with fixed CRCs, including a full DS4 batch.
    uint8_t ds4[BT_SIZE] = {
        0x11, [9] = 2, [35] = 4, [64] = 3, 0x45, 0x63, 0x12, 0x80,
        [74] = 0xe8, 0x50, 0x56, 0x6d
    };
    uint8_t ds5[BT_SIZE] = {
        0x31, [11] = 2, [34] = 3, 0x45, 0x63, 0x12, 0x80,
        [74] = 0x14, 0xf3, 0x86, 0x6f
    };
    struct sample s;
    for (enum model model = DS4; model <= DUALSENSE; ++model) {
        uint8_t *packet = model == DS4 ? ds4 : ds5;
        assert(decode(model, true, packet, BT_SIZE, &s));
        assert(s.pressed && s.count == 1 && s.finger[0].id == 3);
        assert(s.finger[0].x == 0x345 && s.finger[0].y == 0x126);
        assert(!decode(model, false, packet, USB_SIZE, &s));
        for (int len = 0; len < BT_SIZE; ++len)
            assert(!decode(model, true, packet, len, &s));
        for (int i = 0; i < BT_SIZE; ++i) {
            packet[i] ^= 1;
            assert(!decode(model, true, packet, BT_SIZE, &s));
            packet[i] ^= 1;
        }
        enhance(model, packet);
    }
    const uint8_t want4[BT_SIZE] = {0x11, 0xc4, [74] = 0xdf, 0x57, 0xc7, 0x53};
    const uint8_t want5[BT_SIZE] = {0x31, 0, 0x10, [74] = 0xb5, 0x01, 0x15, 0x23};
    assert(!memcmp(want4, ds4, BT_SIZE));
    assert(!memcmp(want5, ds5, BT_SIZE));

    uint8_t usb[USB_SIZE] = {1, [7] = 2, [33] = 1, [35] = 0x80, [39] = 7, 12, 0, 5};
    assert(decode(DS4, false, usb, sizeof usb, &s));
    assert(s.count == 1 && s.pressed && s.finger[0].id == 7);
    assert(s.finger[0].x == 12 && s.finger[0].y == 80);
    usb[33] = 4;
    assert(!decode(DS4, false, usb, sizeof usb, &s));
    usb[33] = 0;
    assert(decode(DS4, false, usb, sizeof usb, &s) && s.button_only && s.pressed);

    uint8_t dual[USB_SIZE] = {1, [10] = 2, [33] = 42, 0x7f, 0x77, 0x43, 43, 8, 0, 4};
    assert(decode(DUALSENSE, false, dual, sizeof dual, &s));
    assert(s.count == 2 && s.pressed && s.finger[0].id == 42 && s.finger[1].id == 43);
    assert(s.finger[0].x == 1919 && s.finger[0].y == 1079);
    dual[34]++;
    assert(!decode(DUALSENSE, false, dual, sizeof dual, &s));
    for (int len = 0; len < USB_SIZE; ++len)
        assert(!decode(DS4, false, usb, len, &s));
}

static void test_motion(void) {
    struct pointer state = {0};
    struct sample s = {.pressed = true, .count = 1, .finger = {{1, 300, 500}, {2, 900, 500}}};
    assert(!track(&state, &s).button_changed);
    s.pressed = false;
    struct change c = track(&state, &s);
    assert(!c.button_changed && !c.dx && !c.dy);
    c = track(&state, &(struct sample){.button_only = true});
    assert(!c.button_changed && !c.dx && !c.dy);
    s.finger[0].x -= 10;
    s.finger[0].y += 20;
    s.pressed = true;
    c = track(&state, &s);
    assert(c.button_changed && c.pressed && c.dx == -10 && c.dy == 20);
    s.finger[0].x = 1800;
    s.finger[0].id = 3;
    c = track(&state, &s);
    assert(!c.dx && !c.button_changed && c.pressed);
    s.count = 0;
    s.pressed = false;
    c = track(&state, &s);
    assert(c.button_changed && !c.pressed);
    s.count = 1;
    s.finger[0].x = 15;
    assert(!track(&state, &s).dx);
    s.count = 2;
    assert(!track(&state, &s).wheel);
    for (int i = 0; i < 2; ++i) {
        s.finger[0].y -= 40;
        s.finger[1].y -= 40;
        c = track(&state, &s);
        assert(!c.dx && !c.dy && c.wheel == i);
    }
    s.finger[0].y += 80;
    s.finger[1].y += 80;
    assert(track(&state, &s).wheel == -1);
}

static bool check(bool (*parse)(FILE *, const char *), const char *text, const char *target) {
    FILE *file = tmpfile();
    assert(file);
    assert(fputs(text, file) >= 0);
    rewind(file);
    bool result = parse(file, target);
    fclose(file);
    return result;
}

static void test_android(void) {
    const char *window = "  mCurrentFocus=Window{ab123 u0 org.example/.Main}\n";
    assert(check(focused, window, "org.example"));
    assert(!check(focused, window, "org.exam"));
    assert(!check(focused, window, "org.example/.Main"));
    assert(!check(focused, "  mCurrentFocus=null\n", "org.example"));
    assert(!check(focused, "mLastFocus=Window{1 u0 org.example/.Main}\n", "org.example"));
    assert(!check(focused, "mCurrentFocus=Window{1 u0 org.example/.Main EXITING}\n", "org.example"));
    assert(!check(focused, "mCurrentFocus=Window{1 u0 com.oculus.vrshell/.Main}\n", "com.oculus.vrshell"));
    assert(!check(focused, "mCurrentFocus=Window{1 u0 org.example/.Main}\nmCurrentFocus=null\n", "org.example"));
    const char *devices = "  Device 9: Test 1\n    Sources: 0x00000101\n"
                          "  Device 10: Test 10\n    Sources: 0x00002002\n";
    assert(check(mouse_registered, devices, "Test 10"));
    assert(!check(mouse_registered, devices, "Test 1"));
}

static void test_extended(void) {
    // Synthetic signed fields, timestamps and counter bits. CRCs calculated
    // offline using Python zlib.crc32 over 0xa1 || report[0:74].
    uint8_t ds4[BT_SIZE] = {
        0x11, [3] = 0, 255, 127, 128, 0x23, 0x95, 0xff, 32, 224, 0x34, 0x12,
        [15] = 0, 128, 255, 127, 1, 0, 0, 0, 0, 32,
        [74] = 0x26, 0x08, 0x1b, 0xb1
    };
    uint8_t ds5[BT_SIZE] = {
        0x31, [2] = 0, 255, 127, 128, 32, 224, 2, 0x23, 0x95, 0xff,
        [17] = 0, 128, 255, 127, 1, 0, 0, 0, 0, 32,
        [29] = 0xab, 0xcd, 0x34, 0x12, [34] = 128, [38] = 128,
        [74] = 0x8c, 0x70, 0x7e, 0x1c
    };
    for (enum model model = DS4; model <= DUALSENSE; ++model) {
        uint8_t *bt = model == DS4 ? ds4 : ds5;
        uint8_t usb[USB_SIZE] = {1};
        memcpy(usb + 1, bt + (model == DS4 ? 3 : 2), USB_SIZE - 1);
        struct gamepad g;
        struct attitude s = {0};
        for (int wireless = 0; wireless < 2; ++wireless) {
            uint8_t *packet = wireless ? bt : usb;
            size_t size = wireless ? BT_SIZE : USB_SIZE;
            assert(read_gamepad(model, wireless, packet, size, &s, &g));
            assert(g.buttons == (model == DS4 ? 0x3952 : 0x7952));
            assert(g.buttons & (1 << CROSS));
            int expected[] = {-127, 127, 0, 0, 32, 224, 1, 1, 0, 0, 0, 32767};
            assert(!memcmp(g.axis, expected, sizeof expected));
            assert(g.gyro[0] == -32768 && g.gyro[1] == 32767 && g.gyro[2] == 1);
            assert(!g.accel[0] && g.accel[1] == 8192 && !g.accel[2]);
            assert(s.ticks == (model == DS4 ? 0x1234u : 0x1234cdabu));
            assert(!read_gamepad(model, wireless, packet, size - 1, &s, &g));
            assert(!read_gamepad(model, wireless, packet, size + 1, &s, &g));
        }
        bt[12] ^= 1;
        assert(!read_gamepad(model, true, bt, BT_SIZE, &s, &g));
        usb[model == DS4 ? 5 : 8] = 0x0f;
        assert(!read_gamepad(model, false, usb, USB_SIZE, &s, &g));
    }
}

static void test_orientation(void) {
    for (enum model model = DS4; model <= DUALSENSE; ++model) {
        uint8_t packet[USB_SIZE] = {1};
        uint8_t *buttons = packet + (model == DS4 ? 5 : 8);
        uint8_t *gyro = packet + (model == DS4 ? 13 : 16);
        uint8_t *timestamp = packet + (model == DS4 ? 10 : 28);
        struct gamepad g;
        struct attitude s = {0};
        buttons[0] = 8; // neutral hat
        gyro[9] = 32; // +1g along Y
        uint32_t ticks = UINT32_MAX - 100;
        unsigned step = model == DS4 ? 750 : 12000; // 4 ms
        for (int i = 0; i <= 500; ++i, ticks += step) {
            // One second stationary, then +90 degrees yaw in one second.
            // Constant +0.5 deg/s static bias throughout. Both clocks wrap.
            unsigned speed = (i > 250 ? 90 * 16 : 0) + 8;
            gyro[2] = speed;
            gyro[3] = speed >> 8;
            for (int j = 0; j < (model == DS4 ? 2 : 4); ++j)
                timestamp[j] = ticks >> (8*j);
            assert(read_gamepad(model, false, packet, sizeof packet, &s, &g));
        }
        assert(g.axis[QX] == 0 && g.axis[QZ] == 0);
        assert(abs(g.axis[QY] - 23170) <= 2 && abs(g.axis[QW] - 23170) <= 2);
        // Duplicates and long gaps are not large rotations.
        for (int i = 0; i < 2; ++i) {
            assert(read_gamepad(model, false, packet, sizeof packet, &s, &g));
            assert(abs(g.axis[QY] - 23170) <= 2);
            timestamp[1] += 100;
            if (model == DUALSENSE) timestamp[2] += 10;
        }
        buttons[2] = 2;
        assert(read_gamepad(model, false, packet, sizeof packet, &s, &g));
        assert(g.axis[QY] == 0 && g.axis[QW] == 32767);
    }
}

static void test_rumble(void) {
    const uint8_t bt4[BT_SIZE] = {
        0x11, 0xc4, 0, 1, 0, 0, 0x34, 0xab, [74] = 0x8b, 0xd1, 0x5c, 0xaf
    };
    const uint8_t bt5[BT_SIZE] = {
        0x31, 0x70, 0x10, 3, 0, 0x34, 0xab, [74] = 0x2d, 0xf0, 0x18, 0xfb
    };
    const uint8_t stop4[BT_SIZE] = {0x11, 0xc4, 0, 1, [74] = 0x37, 0x89, 0xfe, 0x89};
    const uint8_t stop5[BT_SIZE] = {0x31, 0x80, 0x10, 3, [74] = 6, 0xcd, 0x2b, 0xc1};
    const uint8_t usb4[32] = {0x05, 1, 0, 0, 0x34, 0xab};
    const uint8_t usb5[63] = {0x02, 3, 0, 0x34, 0xab};
    uint8_t data[BT_SIZE];
    assert(!rumble_packet(UNKNOWN, true, 0, 0, 0, data));
    assert(rumble_packet(DS4, true, 7, 0xab, 0x34, data) == BT_SIZE);
    assert(!memcmp(data, bt4, BT_SIZE));
    assert(rumble_packet(DUALSENSE, true, 23, 0xab, 0x34, data) == BT_SIZE);
    assert(!memcmp(data, bt5, BT_SIZE));
    assert(rumble_packet(DS4, true, 8, 0, 0, data) == BT_SIZE);
    assert(!memcmp(data, stop4, BT_SIZE));
    assert(rumble_packet(DUALSENSE, true, 8, 0, 0, data) == BT_SIZE);
    assert(!memcmp(data, stop5, BT_SIZE));
    assert(rumble_packet(DS4, false, 7, 0xab, 0x34, data) == sizeof usb4);
    assert(!memcmp(data, usb4, sizeof usb4));
    assert(rumble_packet(DUALSENSE, false, 7, 0xab, 0x34, data) == sizeof usb5);
    assert(!memcmp(data, usb5, sizeof usb5));
}

int main(void) {
    test_extended();
    test_orientation();
    test_rumble();
    test_reports();
    test_motion();
    test_android();
    puts("Sony USB/Bluetooth reports, gestures, orientation, gamepad, rumble and Android guards passed.");
    return 0;
}
