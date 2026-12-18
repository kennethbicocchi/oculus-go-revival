#pragma once
#include <stdint.h>

enum { side = 640, warmups = 6, frames = 24, bytes = side * side * 4 };
struct Result { uint32_t hash, bad; };

// Count bad pixels, not bad channels. FNV-1a covers RGBA in API row order.
static Result check(const uint8_t *pixels, int eye) {
    Result r = {2166136261u, 0};
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x, pixels += 4) {
            int green = ((x / 32 + y / 32) % 2) * 255;
            if (pixels[0] != (1-eye)*255 || pixels[1] != green ||
                pixels[2] != eye*255 || pixels[3] != 255) ++r.bad;
            for (int i = 0; i < 4; ++i) r.hash = (r.hash ^ pixels[i]) * 16777619u;
        }
    }
    return r;
}
