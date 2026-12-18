#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct Module Module;
typedef struct Device Device;
typedef struct { int (*open)(const Module *, const char *, Device **); } Methods;
struct Module {
    uint32_t tag;
    uint16_t api, hal;
    const char *id, *name, *author;
    const Methods *methods;
    void *dso;
    uintptr_t reserved[25];
};
struct Device {
    uint32_t tag, version;
    const Module *module;
    uintptr_t reserved[12];
    int (*close)(Device *);
};
typedef void (*Fn)(void);
typedef struct Gralloc1 Gralloc1;
struct Gralloc1 {
    Device base;
    void (*get_caps)(Gralloc1 *, uint32_t *, int32_t *);
    Fn (*get_fn)(Gralloc1 *, int32_t);
};
_Static_assert(offsetof(Gralloc1, get_fn) == (sizeof(void *) == 8 ? 128 : 68), "gralloc1 ABI");

enum { UNSUPPORTED = 7, PRIVATE_PERFORM = 0x1000 };
// The HAL looks up the Qualcomm gralloc extension at startup. Actual
// allocation is owned by a BufferQueue, never this metadata stub.
static int perform(Gralloc1 *dev, int op, ...) {
    (void)dev; (void)op;
    return UNSUPPORTED;
}
static Fn get_fn(Gralloc1 *dev, int32_t id) {
    (void)dev;
    return id == PRIVATE_PERFORM ? (Fn)perform : NULL;
}
static void get_caps(Gralloc1 *dev, uint32_t *n, int32_t *out) {
    (void)dev; (void)out;
    if (n) *n = 0;
}
static int close_device(Device *device) {
    free(device);
    return 0;
}
static int open_device(const Module *module, const char *name, Device **out) {
    if (!out || !name || strcmp(name, "gralloc")) return -EINVAL;
    *out = NULL;
    Gralloc1 *dev = calloc(1, sizeof(*dev));
    if (!dev) return -ENOMEM;
    dev->base.tag = 0x48574454;
    dev->base.version = 0x100;
    dev->base.module = module;
    dev->base.close = close_device;
    dev->get_fn = get_fn;
    dev->get_caps = get_caps;
    *out = &dev->base;
    return 0;
}
static const Methods methods = {open_device};
static const Module adapter = {
    .tag = 0x48574d54, .api = 0x100, .id = "gralloc", .name = "Go gralloc query adapter",
    .author = "Go", .methods = &methods
};

int hw_get_module(const char *name,const Module **out) {
    if(!name || !out || strcmp(name,"gralloc")) return -ENODEV;
    *out=&adapter;
    return 0;
}
