// One allocation for native EGL and the app-local Marlin Vulkan HAL.
#include <stddef.h>
#include <stdatomic.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

typedef struct AHardwareBuffer GoAHB;
typedef struct {
    uint32_t width, height, layers, format;
    uint64_t usage;
    uint32_t stride, rfu0;
    uint64_t rfu1;
} GoDesc;
_Static_assert(sizeof(GoDesc) == 40, "AHB descriptor ABI");

// Android 7.1.1 system/window.h. The wrapper makes EGL see a real
// ANativeWindowBuffer, never an AHardwareBuffer masquerading as one.
typedef struct GoBase GoBase;
struct GoBase {
    int magic, version;
    void *reserved[4];
    void (*inc)(GoBase *);
    void (*dec)(GoBase *);
};
typedef struct {
    GoBase base;
    int width, height, stride, format, usage;
    void *reserved[2];
    const void *handle;
    void *reserved_proc[8];
} GoNative;
_Static_assert(offsetof(GoNative, handle) == (sizeof(void *) == 8 ? 96 : 60), "native buffer offset");
_Static_assert(sizeof(GoNative) == (sizeof(void *) == 8 ? 168 : 96), "native buffer size");

typedef struct {
    GoNative native;
    atomic_uint refs;
    GoAHB *buffer;
    void (*release)(GoAHB *);
} GoShared;

static void share_inc(GoBase *base) {
    GoShared *s = (GoShared *)base;
    atomic_fetch_add_explicit(&s->refs, 1, memory_order_relaxed);
}
static void share_dec(GoBase *base) {
    GoShared *s = (GoShared *)base;
    if (atomic_fetch_sub_explicit(&s->refs, 1, memory_order_acq_rel) == 1) {
        s->release(s->buffer);
        free(s);
    }
}

static GoShared *share_allocate(void *bridge, uint32_t width, uint32_t height) {
    typedef int (*Alloc)(const GoDesc *, GoAHB **);
    typedef void (*Describe)(GoAHB *, GoDesc *);
    typedef const void *(*Handle)(GoAHB *);
    typedef void (*Release)(GoAHB *);
    Alloc alloc = (Alloc)dlsym(bridge, "AHardwareBuffer_allocate");
    Describe describe = (Describe)dlsym(bridge, "AHardwareBuffer_describe");
    Handle handle = (Handle)dlsym(bridge, "AHardwareBuffer_getNativeHandle");
    Release release = (Release)dlsym(bridge, "AHardwareBuffer_release");
    if (!alloc || !describe || !handle || !release) return NULL;

    GoShared *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    GoDesc d = {.width=width, .height=height, .layers=1, .format=1, .usage=0x300};
    int err = alloc(&d, &s->buffer);
    if (err || !s->buffer) { fprintf(stderr, "share.allocate=%d\n", err); free(s); return NULL; }
    atomic_init(&s->refs, 1);
    s->release = release;
    describe(s->buffer, &d);
    s->native = (GoNative){
        .base={.magic=0x5f626672, .version=sizeof(GoNative), .inc=share_inc, .dec=share_dec},
        .width=d.width, .height=d.height, .stride=d.stride, .format=d.format, .usage=(int)d.usage,
        .handle=handle(s->buffer)};
    if (!s->native.handle || d.width != width || d.height != height || d.stride < d.width ||
            d.format != 1 || d.layers != 1 || d.usage != 0x300) {
        share_dec(&s->native.base);
        return NULL;
    }
    printf("share.gralloc=%ux%u stride=%u usage=0x%llx\n", d.width, d.height, d.stride,
           (unsigned long long)d.usage);
    return s;
}
