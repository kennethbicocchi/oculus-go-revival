// Host-only fixtures for ABI validation and lifetime. No GPU result.
#define HOST_TEST
#include "bridge.c"
#include <assert.h>

static GoLayout fixture;
static int releases;
static int allocate_fixture(int width, int height, int format, int usage, Handle *out, int *stride) {
    assert(width == 64 && height == 64 && format == 1 && usage == 0x300);
    *out = (Handle)&fixture;
    *stride = 64;
    return 0;
}
static int release_fixture(Handle h) {
    assert(h == (Handle)&fixture);
    ++releases;
    return 0;
}

int main(void) {
    GoLayout valid = {.header={12, 2, 17}, .fd=7, .meta=8, .magic=0x676d736d,
        .flags=8, .size=16384, .format=1, .width=64, .height=64};
    fixture = valid;
    Desc desc = {.width=64, .height=64, .stride=64, .layers=1, .format=1, .usage=0x300};
    allocate = allocate_fixture;
    dispose = release_fixture;

    Buffer *b;
    assert(!AHardwareBuffer_allocate(&desc, &b));
    assert(AHardwareBuffer_getNativeHandle(b) == (Handle)&fixture);
    AHardwareBuffer_acquire(b);
    assert(go_prepare_marlin(b) == -EBUSY);
    AHardwareBuffer_release(b);
    assert(go_prepare_marlin(b) == 0);
    assert(go_prepare_marlin(b) == -EBUSY);
    const MarlinLayout *m = (const MarlinLayout *)AHardwareBuffer_getNativeHandle(b);
    assert(m->fd == valid.fd && m->meta == valid.meta && m->format == 1 && m->size == valid.size);
    assert(m->header.ints == 25 && m->header.fds == 2 && m->layers == 1);
    assert(m->producer == 0x200 && m->consumer == 0x100);
    AHardwareBuffer_release(b);
    assert(releases == 1 && !buffers && fixture.size == valid.size);

    MarlinLayout out;
    GoLayout large = valid;
    large.width = 1280;
    large.height = 736;
    large.size = 1280 * 736 * 4;
    Desc odd = {.width=1001, .height=733, .layers=1, .stride=1280, .format=1, .usage=0x300};
    assert(!marlin_layout(&out, &odd, (Handle)&large));
    assert(out.width == 1280 && out.requested_width == 1001);
    assert(out.height == 736 && out.requested_height == 733);
    odd.width = 1280;
    assert(marlin_layout(&out, &odd, (Handle)&large) == -ENOTSUP);

#define REJECT(field, value) do { GoLayout bad = valid; bad.field = (value); \
    assert(marlin_layout(&out, &desc, (Handle)&bad) == -ENOTSUP); } while (0)
    REJECT(header.version, 0);
    REJECT(header.ints, 25);
    REJECT(header.fds, 1);
    REJECT(magic, 0);
    REJECT(flags, 0x408);
    REJECT(flags, 0x8000008);
    REJECT(fd, -1);
    REJECT(meta, -1);
    REJECT(offset, 1280);
    REJECT(format, 2);
    REJECT(width, 32);
    REJECT(height, 32);
    REJECT(size, 16383);
#undef REJECT
    puts("host layout fixtures passed");
}
