// Local Qualcomm gralloc1 private PERFORM subset for the marlin HAL test.
// Link only into the dedicated shell probe with --export-dynamic-symbol=hw_get_module.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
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
typedef struct Gralloc0 Gralloc0;
struct Gralloc0 {
    Module base;
    Fn register_buffer, unregister_buffer, lock, unlock;
    int (*perform)(const Gralloc0 *, int, ...);
};
typedef struct Gralloc1 Gralloc1;
struct Gralloc1 {
    Device base;
    void (*get_caps)(Gralloc1 *, uint32_t *, int32_t *);
    Fn (*get_fn)(Gralloc1 *, int32_t);
    const Gralloc0 *stock;
};
_Static_assert(offsetof(Gralloc0, perform) == (sizeof(void *) == 8 ? 280 : 144), "gralloc0 ABI");
_Static_assert(offsetof(Gralloc1, get_fn) == (sizeof(void *) == 8 ? 128 : 68), "gralloc1 ABI");

enum { BAD_VALUE = 3, UNSUPPORTED = 7, PRIVATE_PERFORM = 0x1000, GET_STRIDE = 2 };
static int perform(Gralloc1 *dev, int op, ...) {
    fprintf(stderr, "gralloc.perform=%d\n", op);
    if (op != GET_STRIDE) return UNSUPPORTED;
    va_list ap;
    va_start(ap, op);
    int width = va_arg(ap, int);
    int format = va_arg(ap, int);
    int *stride = va_arg(ap, int *);
    va_end(ap);
    if (width <= 0 || width > 4096 || format < 1 || format > 4 || !stride) return BAD_VALUE;
    int r = dev->stock->perform(dev->stock, op, width, format, stride);
    return r == 0 && *stride >= width ? 0 : UNSUPPORTED;
}
static Fn get_fn(Gralloc1 *dev, int32_t id) {
    fprintf(stderr, "gralloc.getFunction=0x%x\n", (unsigned)id);
    return id == PRIVATE_PERFORM && dev->stock->perform ? (Fn)perform : NULL;
}
static void get_caps(Gralloc1 *dev, uint32_t *n, int32_t *out) {
    (void)dev; (void)out;
    if (n) *n = 0;
}
static int close_device(Device *device) {
    free(device);
    return 0;
}
static const Gralloc0 *stock;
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
    dev->stock = stock;
    *out = &dev->base;
    return 0;
}
static const Methods methods = {open_device};
static const Module adapter = {
    .tag = 0x48574d54, .api = 0x100, .id = "gralloc", .name = "Go gralloc query adapter",
    .author = "Go", .methods = &methods
};

static int (*system_get)(const char *, const Module **);
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void init(void) {
    void *h = dlopen("libhardware.so", RTLD_LOCAL | RTLD_NOW);
    if (!h) return;
    system_get = (int (*)(const char *, const Module **))dlsym(h, "hw_get_module");
    const Module *m = NULL;
    if (!system_get || system_get("gralloc", &m) || !m || m->tag != 0x48574d54 ||
        !m->id || strcmp(m->id, "gralloc") || m->api != 1) return;
    const Gralloc0 *g = (const Gralloc0 *)m;
    if (g->perform) stock = g;
}
int hw_get_module(const char *id, const Module **out) {
    pthread_once(&once, init);
    if (!id || !out) return -EINVAL;
    *out = NULL;
    Dl_info caller;
    if (!strcmp(id, "gralloc") && dladdr(__builtin_return_address(0), &caller)
            && caller.dli_fname && strrchr(caller.dli_fname, '/')
            && !strcmp(strrchr(caller.dli_fname, '/'), "/marlin.so")) {
        fprintf(stderr, "gralloc.adapter=%s\n", stock ? "present" : "absent");
        if (!stock) return -ENODEV;
        *out = &adapter;
        return 0;
    }
    return system_get ? system_get(id, out) : -ENODEV;
}
