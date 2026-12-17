#include "gamepad.h"

#include <string.h>
#include <zlib.h>

enum model identify(unsigned vendor, unsigned product) {
    if (vendor != 0x054c) return UNKNOWN;
    switch (product) {
    case 0x05c4:
    case 0x09cc: return DS4;
    case 0x0ce6: return DUALSENSE;
    default: return UNKNOWN;
    }
}

// hidraw strips the HIDP header, which Sony includes in the Bluetooth CRC.
static void checksum(uint8_t header, const uint8_t *packet, uint8_t crc[4]) {
    uLong sum = crc32(crc32(0, &header, 1), packet, BT_SIZE - 4);
    for (int i = 0; i < 4; ++i) crc[i] = (uint8_t)(sum >> (8 * i));
}

void enhance(enum model model, uint8_t packet[BT_SIZE]) {
    // Enable full reports without changing lights or rumble.
    memset(packet, 0, BT_SIZE);
    if (model == DS4) {
        packet[0] = 0x11;
        packet[1] = 0xc4; // HID, CRC, 4 ms
    } else {
        packet[0] = 0x31;
        packet[2] = 0x10; // DualSense output tag
    }
    checksum(0xa2, packet, packet + BT_SIZE - 4);
}

// Only the classic two-motor effect. No LEDs, microphones or adaptive triggers.
size_t rumble_packet(enum model model, bool bluetooth, unsigned sequence,
                     uint8_t strong, uint8_t weak, uint8_t packet[BT_SIZE]) {
    if (model != DS4 && model != DUALSENSE) return 0;
    if (bluetooth) {
        enhance(model, packet);
        if (model == DUALSENSE) packet[1] = (sequence & 15) << 4;
    } else {
        memset(packet, 0, BT_SIZE);
        packet[0] = model == DS4 ? 0x05 : 0x02;
    }
    uint8_t *base = packet + (bluetooth ? 3 : 1);
    base[0] = model == DS4 ? 1 : 3;
    int motor = model == DS4 ? 3 : 2;
    base[motor] = weak;
    base[motor + 1] = strong;
    if (bluetooth) checksum(0xa2, packet, packet + BT_SIZE - 4);
    return bluetooth ? BT_SIZE : (model == DS4 ? 32 : 63);
}

bool decode(enum model model, bool bluetooth, const uint8_t *packet, size_t size,
            struct sample *out) {
    // Offsets from the Sony reports documented in Linux hid-playstation.c.
    if (model == UNKNOWN) return false;
    if (bluetooth) {
        if (size != BT_SIZE || packet[0] != (model == DS4 ? 0x11 : 0x31)) return false;
        uint8_t crc[4];
        checksum(0xa1, packet, crc);
        if (memcmp(crc, packet + BT_SIZE - 4, 4)) return false;
    } else if (size != USB_SIZE || packet[0] != 0x01) {
        return false;
    }

    const uint8_t *base = packet + 1;
    if (bluetooth) base += model == DS4 ? 2 : 1;
    struct sample sample = {.pressed = (base[model == DS4 ? 6 : 9] & 2) != 0};
    const uint8_t *points = base + 32;
    if (model == DS4) {
        // Each entry contains a timestamp and two contacts. Use the last
        // sample in the batch. Zero means no new touch sample this frame.
        int count = base[32];
        if (count > (bluetooth ? 4 : 3)) return false;
        if (!count) {
            sample.button_only = true;
            *out = sample;
            return true;
        }
        points = base + 34 + (count - 1) * 9;
    }
    for (int i = 0; i < 2; ++i) {
        const uint8_t *p = points + 4 * i;
        if (p[0] & 0x80) continue;
        int x = p[1] | ((p[2] & 15) << 8);
        int y = (p[2] >> 4) | (p[3] << 4);
        if (x >= 1920 || y >= (model == DS4 ? 942 : 1080)) return false;
        sample.finger[sample.count++] = (struct contact){p[0], x, y};
    }
    *out = sample;
    return true;
}

struct change track(struct pointer *pointer, const struct sample *sample) {
    struct change change = {0};
    if (!pointer->ready) {
        // Don't synthesize a down from a press that predates startup.
        if (sample->pressed) return change;
        pointer->ready = true;
    }
    const struct sample *last = &pointer->last;
    change.pressed = sample->pressed;
    change.button_changed = last->pressed != sample->pressed;
    if (sample->button_only) {
        pointer->last.pressed = sample->pressed;
        return change;
    }

    bool continuous = last->count == sample->count;
    for (int i = 0; i < sample->count; ++i)
        continuous &= last->finger[i].id == sample->finger[i].id;
    if (continuous && sample->count == 1) {
        change.dx = sample->finger[0].x - last->finger[0].x;
        change.dy = sample->finger[0].y - last->finger[0].y;
    } else if (continuous && sample->count == 2) {
        // One wheel step per 80 units of mean vertical displacement.
        for (int i = 0; i < 2; ++i)
            pointer->scroll += last->finger[i].y - sample->finger[i].y;
        change.wheel = pointer->scroll / 160;
        pointer->scroll %= 160;
    } else {
        pointer->scroll = 0;
    }
    pointer->last = *sample;
    return change;
}

// Android 7.1.1 WindowState.toString() prints Window{hex uN package/activity}.
// Reject ambiguous dumps, null, exiting windows and unrelated window titles.
bool focused(FILE *dump, const char *package) {
    const char key[] = "mCurrentFocus=";
    const char valid[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._";
    size_t len = strlen(package);
    if (!len || strspn(package, valid) != len || !strncmp(package, "com.oculus.", 11))
        return false;
    bool found = false;
    char line[1024];
    while (fgets(line, sizeof line, dump)) {
        const char *p = line + strspn(line, " \t");
        if (strncmp(p, key, sizeof key - 1)) continue;
        if (found) return false;
        p += sizeof key - 1;
        if (strncmp(p, "Window{", 7)) return false;
        p += 7;
        size_t n = strspn(p, "0123456789abcdef");
        if (!n || strncmp(p + n, " u", 2)) return false;
        p += n + 2;
        n = strspn(p, "0123456789");
        if (!n || p[n] != ' ') return false;
        p += n + 1;
        if (strncmp(p, package, len) || p[len] != '/') return false;
        p += len + 1;
        n = strcspn(p, "} \t\r\n");
        if (!n || strcmp(p + n, "}\n")) return false;
        found = true;
    }
    return found && !ferror(dump);
}

bool mouse_registered(FILE *dump, const char *name) {
    char line[1024];
    bool ours = false, found = false;
    while (fgets(line, sizeof line, dump)) {
        char *p = line + strspn(line, " \t");
        p[strcspn(p, "\r\n")] = 0;
        if (!strncmp(p, "Device ", 7)) {
            const char *colon = strstr(p, ": ");
            ours = colon && !strcmp(colon + 2, name);
        }
        if (ours && !strcmp(p, "Sources: 0x00002002")) found = true;
    }
    return found && !ferror(dump);
}
