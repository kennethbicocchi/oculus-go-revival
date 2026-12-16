#include "pad.h"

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

int main(void) {
    test_reports();
    test_motion();
    test_android();
    puts("Sony USB/Bluetooth reports, gesture mapping and Android guards passed.");
    return 0;
}
