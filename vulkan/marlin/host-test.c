#define HOST_TEST
#include "bridge.c"
#include <assert.h>

struct NativeHandle { unsigned id; };
static struct NativeHandle token = {67};
static int allocated, released;

static int fake_alloc(int w, int h, int fmt, int usage, Handle *out, int *stride) {
    assert(w == 64 && h == 64 && fmt == 1 && usage == 0x300);
    *out = &token;
    *stride = 128;
    allocated++;
    return 0;
}
static int fake_free(Handle h) {
    assert(h == &token);
    released++;
    return 0;
}
static int fail(int w, int h, int fmt, int usage, Handle *out, int *stride) {
    (void)w; (void)h; (void)fmt; (void)usage; (void)out; (void)stride;
    return -ENOMEM;
}
static void *refs(void *opaque) {
    Buffer *b = opaque;
    for (int i = 0; i < 1000; ++i) {
        AHardwareBuffer_acquire(b);
        Handle h = AHardwareBuffer_getNativeHandle(b);
        assert(h == &token && h->id == 67);
        AHardwareBuffer_release(b);
    }
    return NULL;
}
int main(void) {
    allocate = fake_alloc;
    dispose = fake_free;
    assert(go_buffer_test() == 0);
    assert(allocated == 1 && released == 1);
    Desc d = {.width=64, .height=64, .layers=1, .format=1, .usage=0x300};
    Buffer *b = NULL;
    assert(AHardwareBuffer_allocate(&d, &b) == 0);
    pthread_t threads[4];
    for (int i = 0; i < 4; ++i) assert(!pthread_create(&threads[i], NULL, refs, b));
    for (int i = 0; i < 4; ++i) assert(!pthread_join(threads[i], NULL));
    Desc actual;
    AHardwareBuffer_describe(b, &actual);
    assert(actual.stride == 128 && actual.format == 1 && released == 1);
    AHardwareBuffer_release(b);
    assert(allocated == 2 && released == 2 && !buffers);
    d.layers = 2;
    assert(AHardwareBuffer_allocate(&d, &b) == -ENOTSUP && !b);
    d.layers = 1;
    d.usage |= UINT64_C(1) << 46;
    assert(AHardwareBuffer_allocate(&d, &b) == -ENOTSUP && !b);
    d.usage = 0x300;
    d.rfu0 = 1;
    assert(AHardwareBuffer_allocate(&d, &b) == -EINVAL && !b);
    d.rfu0 = 0;
    allocate = fail;
    assert(AHardwareBuffer_allocate(&d, &b) == -ENOMEM && !b);
    assert(allocated == 2 && released == 2 && !buffers);
    puts("host gralloc fixture: reference lifetime, descriptors and errors passed");
}
