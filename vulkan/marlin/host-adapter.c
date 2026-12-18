#include "adapter.c"
#include <assert.h>
static int stock_perform(const Gralloc0 *g, int op, ...) {
    assert(g == stock && op == 2);
    va_list args;
    va_start(args, op);
    assert(va_arg(args, int) == 71);
    assert(va_arg(args, int) == 1);
    int *output = va_arg(args, int *);
    va_end(args);
    *output = 96;
    return 0;
}
int main(void) {
    const Gralloc0 sample = {.perform=stock_perform};
    stock = &sample;
    Device *dev = NULL;
    assert(adapter.methods->open(&adapter, "gpu0", &dev) == -EINVAL && !dev);
    assert(adapter.methods->open(&adapter, "gralloc", &dev) == 0 && dev);
    Gralloc1 *g = (Gralloc1 *)dev;
    assert(!g->get_fn(g, 7));
    int (*fn)(Gralloc1 *, int, ...) = (int (*)(Gralloc1 *, int, ...))g->get_fn(g, 0x1000);
    assert(fn);
    int stride = 0;
    assert(fn(g, GET_STRIDE, 71, 1, &stride) == 0 && stride == 96);
    assert(fn(g, GET_STRIDE, 71, 5, &stride) == BAD_VALUE);
    assert(fn(g, 99) == UNSUPPORTED);
    assert(!dev->close(dev));
    puts("Private perform adapter fixture passed");
}
