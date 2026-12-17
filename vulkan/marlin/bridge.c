// API 25 process-local subset of AHardwareBuffer for an offscreen driver test.
// Opaque handles belong to this process. Never accept GraphicBuffer, Binder,
// ANativeWindowBuffer or other externally allocated objects as our handles.
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t width, height, layers, format;
    uint64_t usage;
    uint32_t stride, rfu0;
    uint64_t rfu1;
} Desc;
_Static_assert(sizeof(Desc) == 40 && offsetof(Desc, usage) == 16, "AHardwareBuffer_Desc ABI");

typedef struct NativeHandle NativeHandle;
typedef const NativeHandle *Handle;
typedef int (*Alloc)(int, int, int, int, Handle *, int *);
typedef int (*Free)(Handle);

#if defined(GO_APP_BUFFER)
#include "app/queue.h"
#elif !defined(HOST_TEST)
#include <dlfcn.h>
#include <unistd.h>
// Prefixes of hardware.h and gralloc.h from Android 7.1.1. The Go has
// gralloc module API 0.1 in both ABIs. Never treat gralloc1 as gralloc0.
typedef struct Module Module;
typedef struct {
    uint32_t tag, version;
    const Module *module;
    uintptr_t reserved[12];
    int (*close)(void *);
} Device;
typedef struct { int (*open)(const Module *, const char *, Device **); } Methods;
struct Module {
    uint32_t tag;
    uint16_t api, hal;
    const char *id, *name, *author;
    const Methods *methods;
};
typedef struct Allocator Allocator;
struct Allocator {
    Device base;
    int (*alloc)(Allocator *, int, int, int, int, Handle *, int *);
    int (*free)(Allocator *, Handle);
};
static Allocator *device;
static pthread_once_t init = PTHREAD_ONCE_INIT;

static void open_allocator(void) {
    void *lib = dlopen("libhardware.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    typedef int (*Get)(const char *, const Module **);
    Get get = (Get)dlsym(lib, "hw_get_module");
    const Module *m = NULL;
    Device *base = NULL;
    if (!get || get("gralloc", &m) || !m || m->tag != 0x48574d54 ||
        !m->id || strcmp(m->id, "gralloc") || m->api != 1 ||
        !m->methods || !m->methods->open || m->methods->open(m, "gpu0", &base) ||
        !base || base->tag != 0x48574454) return;
    Allocator *a = (Allocator *)base;
    if (a->alloc && a->free) device = a;
}
static int allocate(int w, int h, int format, int usage, Handle *handle, int *stride) {
    pthread_once(&init, open_allocator);
    return device ? device->alloc(device, w, h, format, usage, handle, stride) : -ENODEV;
}
static int dispose(Handle handle) { return device->free(device, handle); }

// Nougat inlined this operation. Use the existing trace FD, never open a new one.
static pthread_once_t trace_init = PTHREAD_ONCE_INIT;
static int *trace_fd;
static void find_trace_fd(void) {
    void *lib = dlopen("libcutils.so", RTLD_NOW | RTLD_LOCAL);
    if (lib) trace_fd = (int *)dlsym(lib, "atrace_marker_fd");
}
void atrace_end_body(void) {
    int saved = errno;
    pthread_once(&trace_init, find_trace_fd);
    if (trace_fd && *trace_fd >= 0) (void)write(*trace_fd, "E", 1);
    errno = saved;
}
#else
static Alloc allocate;
static Free dispose;
#endif

#include "layout.h"

typedef struct Buffer {
    Desc desc;
    Handle handle;
    unsigned refs;
    struct Buffer *next;
    MarlinLayout marlin;
    int translated;
} Buffer;
static Buffer *buffers;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// Look up by address first. The caller has to retain its reference until
// done with the native handle, just as with AHardwareBuffer_getNativeHandle.
static Buffer **lookup(const Buffer *p) {
    Buffer **link = &buffers;
    while (*link && *link != p) link = &(*link)->next;
    if (!*link) {
        // A void-returning reference operation on a foreign pointer cannot
        // report ENOTSUP safely. Terminate this disposable process instead.
        fputs("unsupported foreign hardware buffer\n", stderr);
        abort();
    }
    return link;
}

int AHardwareBuffer_allocate(const Desc *d, Buffer **out) {
    if (!out) return -EINVAL;
    *out = NULL;
    if (!d || !d->width || !d->height || !d->layers || d->rfu0 || d->rfu1) return -EINVAL;
    // Android's original four RGB(A) formats share HAL pixel-format numbers.
    // Map only texture and render-target usage bits.
    if (d->layers != 1 || d->width > 4096 || d->height > 4096 ||
        d->format < 1 || d->format > 4 || !d->usage || (d->usage & ~UINT64_C(0x300))) {
        fprintf(stderr, "unsupported AHB %ux%ux%u format=%u usage=0x%llx\n",
                d->width, d->height, d->layers, d->format, (unsigned long long)d->usage);
        return -ENOTSUP;
    }
    Buffer *b = calloc(1, sizeof(*b));
    if (!b) return -ENOMEM;
    int stride = 0;
    int r = allocate(d->width, d->height, d->format, (int)d->usage, &b->handle, &stride);
    if (r || !b->handle || stride < (int)d->width) {
        if (!r && b->handle) dispose(b->handle);
        free(b);
        return r < 0 ? r : -EIO;
    }
    b->desc = *d;
    b->desc.stride = stride;
    b->refs = 1;
    pthread_mutex_lock(&lock);
    b->next = buffers;
    buffers = b;
    pthread_mutex_unlock(&lock);
    *out = b;
    return 0;
}
void AHardwareBuffer_acquire(Buffer *p) {
    pthread_mutex_lock(&lock);
    Buffer *b = *lookup(p);
    if (b->refs == UINT_MAX) abort();
    b->refs++;
    pthread_mutex_unlock(&lock);
}
void AHardwareBuffer_release(Buffer *p) {
    pthread_mutex_lock(&lock);
    Buffer **link = lookup(p), *b = *link;
    int last = --b->refs == 0;
    if (last) *link = b->next;
    pthread_mutex_unlock(&lock);
    if (last) {
        if (dispose(b->handle)) {
            fputs("gralloc free failed\n", stderr);
            abort();
        }
        free(b);
    }
}
void AHardwareBuffer_describe(const Buffer *p, Desc *out) {
    pthread_mutex_lock(&lock);
    *out = (*lookup(p))->desc;
    pthread_mutex_unlock(&lock);
}
Handle AHardwareBuffer_getNativeHandle(const Buffer *p) {
    pthread_mutex_lock(&lock);
    Buffer *b = *lookup(p);
    Handle h = b->translated ? (Handle)&b->marlin : b->handle;
    pthread_mutex_unlock(&lock);
    return h;
}
// Opt in exactly once before the hardware buffer is given to Vulkan.
// The caller keeps its original native handle for the stock EGL driver.
int go_prepare_marlin(Buffer *p) {
    pthread_mutex_lock(&lock);
    Buffer *b = *lookup(p);
    int r = b->refs == 1 && !b->translated ?
        marlin_layout(&b->marlin, &b->desc, b->handle) : -EBUSY;
    if (!r) b->translated = 1;
    pthread_mutex_unlock(&lock);
    return r;
}

int go_buffer_test(void) {
    Desc d = {.width = 64, .height = 64, .layers = 1, .format = 1, .usage = 0x300};
    Buffer *b = NULL;
    int r = AHardwareBuffer_allocate(&d, &b);
    if (r) return r;
    Handle h = AHardwareBuffer_getNativeHandle(b);
    AHardwareBuffer_acquire(b);
    AHardwareBuffer_release(b);
    Desc actual;
    AHardwareBuffer_describe(b, &actual);
    r = actual.width == 64 && actual.height == 64 && actual.stride >= 64 &&
        actual.format == 1 && actual.usage == 0x300 && actual.layers == 1 &&
        h && h == AHardwareBuffer_getNativeHandle(b) ? 0 : -EIO;
    AHardwareBuffer_release(b);
    return r;
}
