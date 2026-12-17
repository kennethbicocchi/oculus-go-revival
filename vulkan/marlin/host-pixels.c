#include "pixels.h"
#include <assert.h>

int main(void) {
    static uint8_t pixels[SIDE][SIDE][4];
    const uint32_t expected[EYES] = {0xf6e1ddc5u, 0xc7ceddc5u};
    for (unsigned eye = 0; eye < EYES; eye++) {
        for (unsigned y = 0; y < SIDE; y++) {
            for (unsigned x = 0; x < SIDE; x++) {
                pixels[y][x][0] = eye ? 0 : 255;
                pixels[y][x][1] = ((x/32 + y/32) % 2) * 255;
                pixels[y][x][2] = eye ? 255 : 0;
                pixels[y][x][3] = 255;
            }
        }
        uint32_t hash;
        assert(!verify_eye(&pixels[0][0][0], eye, 0, &hash) && hash == expected[eye]);
        assert(verify_eye(&pixels[0][0][0], 1 - eye, 0, &hash) == SIDE * SIDE);
        for (unsigned y = 0; y < SIDE; y++) {
            for (unsigned x = 0; x < SIDE; x++) {
                if (x >= 17 && x < 623 && y >= 17 && y < 623) continue;
                pixels[y][x][0] = 255;
                pixels[y][x][1] = 0;
                pixels[y][x][2] = 255;
            }
        }
        assert(!verify_eye(&pixels[0][0][0], eye, 1, &hash));
        printf("border eye.%u fnv1a=%08x\n", eye, hash);
        pixels[SIDE-1][SIDE-1][3] = 0;
        assert(verify_eye(&pixels[0][0][0], eye, 1, &hash) == 1 && hash != expected[eye]);
    }
    assert(!compare_ms((double[]){1.5}, (double[]){1.5}));
    assert(compare_ms((double[]){1.5}, (double[]){1.75}) < 0);
    assert(compare_ms((double[]){2.5}, (double[]){1.75}) > 0);
    double descending[SAMPLES];
    for (int i = 0; i < SAMPLES; i++) descending[i] = SAMPLES - i;
    puts("Host timing fixture (synthetic numbers)");
    print_times(descending);
    assert(descending[0] == 1 && descending[SAMPLES-1] == SAMPLES);
    puts("Both layers, swapped eyes and final-pixel corruption passed");
}
