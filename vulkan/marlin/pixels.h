#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { SIDE = 640, EYES = 2, WARMUP = 6, SAMPLES = 24, INSET = 17 };
static unsigned verify_eye(const uint8_t *pixels, unsigned eye, int border, uint32_t *hash) {
    uint32_t h = UINT32_C(2166136261);
    unsigned bad = 0;
    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < SIDE; ++x, pixels += 4) {
            for (int c = 0; c < 4; c++) h = (h ^ pixels[c]) * UINT32_C(16777619);
            int edge = border && (x < INSET || y < INSET || x >= SIDE-INSET || y >= SIDE-INSET);
            int red = eye == 0 || edge;
            int green = ((x ^ y) & 32) && !edge;
            int blue = eye == 1 || edge;
            if (pixels[0] != red * 255 || pixels[1] != green * 255 ||
                pixels[2] != blue * 255 || pixels[3] != 255) {
                if (!bad) fprintf(stderr, "eye.%u first mismatch (%u,%u) = %u,%u,%u,%u\n",
                                  eye, x, y, pixels[0], pixels[1], pixels[2], pixels[3]);
                ++bad;
            }
        }
    }
    *hash = h;
    return bad;
}
static int compare_ms(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static void print_times(double *ms) {
    double total = 0;
    for (int i = 0; i < SAMPLES; i++) total += ms[i];
    qsort(ms, SAMPLES, sizeof(*ms), compare_ms);
    double median = (ms[(SAMPLES - 1) / 2] + ms[SAMPLES / 2]) / 2;
    printf("draw.wall_ms mean=%.3f min=%.3f median=%.3f p95=%.3f max=%.3f total=%.3f MPix/s=%.2f\n",
           total/SAMPLES, ms[0], median, ms[(95*SAMPLES+99)/100-1], ms[SAMPLES-1], total,
           SIDE * SIDE * EYES * SAMPLES / (1000.0 * total));
}
