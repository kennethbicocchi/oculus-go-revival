// Host regression test for the exact shader pattern. Validate output with spirv-val.
#include "view_index.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void reject(uint32_t *src, size_t n, uint32_t *out) {
    size_t capacity = n;
    assert(go_view_index(src, n, 0, out, &capacity) != 0 && !capacity);
}
static void mutation(uint32_t *src, size_t n, uint32_t *out, size_t pos, uint32_t value) {
    uint32_t original = src[pos];
    src[pos] = value;
    reject(src, n, out);
    src[pos] = original;
}

int main(int argc, char **argv) {
    assert(argc == 4);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fseek(f, 0, SEEK_END) == 0);
    long length = ftell(f);
    assert(length > 20 && length < 1024 * 1024 && !(length % 4));
    rewind(f);
    size_t n = (size_t)length / 4;
    uint32_t *src = malloc(length), *out = malloc(length), *saved = malloc(length);
    assert(src && out && saved && fread(src, 4, n, f) == n && !fclose(f));
    memcpy(saved, src, length);
    uint32_t view = 0, ids[32];
    size_t loads = 0, last_load = 0, decoration = 0, entry = 0, variable = 0;
    for (size_t i = 5, count; i < n; i += count) {
        count = src[i] >> 16;
        assert(count && count <= n - i);
        uint32_t op = src[i] & 65535;
        if (op == 15) entry = i;
        if (op == 71 && count == 4 && src[i+2] == 11 && src[i+3] == 4440) {
            view = src[i+1];
            decoration = i;
        }
        if (op == 59 && count == 4 && src[i+2] == view) variable = i;
        if (op == 61 && count == 4 && src[i+3] == view) {
            assert(loads < 32);
            ids[loads++] = src[i+2];
            last_load = i;
        }
    }
    assert(view && variable && entry && loads);
    for (uint32_t eye = 0; eye < 2; ++eye) {
        size_t words = n;
        assert(!go_view_index(src, n, eye, out, &words));
        assert(words < n && !memcmp(src, out, 20) && !memcmp(src, saved, length));
        size_t found = 0;
        for (size_t i = 5, count; i < words; i += count) {
            count = out[i] >> 16;
            assert(count && count <= words - i);
            uint32_t op = out[i] & 65535;
            assert(!(op == 17 && out[i+1] == 4439));
            assert(!(op == 71 && count == 4 && out[i+2] == 11 && out[i+3] == 4440));
            if (op == 43 && count == 4 && found < loads && out[i+2] == ids[found]) {
                assert(out[i+3] == eye && out[i+1] == src[last_load+1]);
                ++found;
            }
        }
        assert(found == loads);
        f = fopen(argv[eye+2], "wb");
        assert(f && fwrite(out, 4, words, f) == words && !fclose(f));
        reject(out, words, saved);
    }
    for (size_t i = 0; i < n; ++i) reject(src, i, out);
    size_t count = n;
    assert(go_view_index(src, n, 2, out, &count) != 0 && !count);
    count = n - 1;
    assert(go_view_index(src, n, 0, out, &count) != 0 && !count);
    count = n;
    assert(go_view_index(src, n, 0, src, &count) != 0 && !count);
    mutation(src, n, out, 0, 0);
    mutation(src, n, out, 5, 0);
    mutation(src, n, out, 5, 0xffff0000);
    mutation(src, n, out, entry+1, 5);  // compute
    mutation(src, n, out, decoration+3, 42); // VertexIndex
    mutation(src, n, out, variable+3, 3); // Output
    mutation(src, n, out, last_load, (4u << 16) | 83); // indirect pointer use via OpCopyObject
    mutation(src, n, out, last_load+1, 0); // wrong type
    printf("%s: two eyes, %zu direct load(s), rejection cases passed\n", argv[1], loads);
    free(saved);
    free(out);
    free(src);
    return 0;
}
