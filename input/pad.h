#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum model { UNKNOWN, DS4, DUALSENSE };
enum { BT_SIZE = 78, USB_SIZE = 64 };

struct contact {
    int id, x, y;
};

struct sample {
    bool pressed, button_only;
    int count;
    struct contact finger[2];
};

struct pointer {
    struct sample last;
    int scroll;
    bool ready;
};

struct change {
    int dx, dy, wheel;
    bool button_changed, pressed;
};

enum model identify(unsigned vendor, unsigned product);
void enhance(enum model model, uint8_t packet[BT_SIZE]);
bool decode(enum model model, bool bluetooth, const uint8_t *packet, size_t size,
            struct sample *out);
struct change track(struct pointer *pointer, const struct sample *sample);
bool focused(FILE *dump, const char *package);
bool mouse_registered(FILE *dump, const char *name);
