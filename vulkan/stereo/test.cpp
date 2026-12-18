#include "checker.h"

#include <assert.h>
#include <stdio.h>

int main() {
    static uint8_t pixels[bytes];
    const uint32_t expected[] = {0xf6e1ddc5u, 0xc7ceddc5u};
    for (int eye = 0; eye < 2; ++eye) {
        for (int i = 0; i < side * side; ++i) {
            pixels[4*i] = eye ? 0 : 255;
            pixels[4*i+1] = ((i % side ^ i / side) & 32) ? 255 : 0;
            pixels[4*i+2] = eye ? 255 : 0;
            pixels[4*i+3] = 255;
        }
        Result r = check(pixels, eye);
        assert(!r.bad && r.hash == expected[eye]);
        assert(check(pixels, 1-eye).bad == side * side);
        pixels[0] ^= 1;
        pixels[1] ^= 1;
        pixels[bytes-1] ^= 1;
        r = check(pixels, eye);
        assert(r.bad == 2 && r.hash != expected[eye]);
    }
    puts("Both checkerboard layers, swapped eyes, corrupt color and alpha passed.");
}
