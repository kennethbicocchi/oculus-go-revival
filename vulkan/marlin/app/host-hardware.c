#include <assert.h>
#include "hardware.c"

int main(void) {
    const Module *m=NULL;
    assert(hw_get_module("unrelated",&m)==-ENODEV && !m);
    assert(!hw_get_module("gralloc",&m) && m->tag==0x48574d54);
    Device *d=NULL;
    assert(m->methods->open(m,"gpu0",&d)==-EINVAL && !d);
    assert(!m->methods->open(m,"gralloc",&d) && d->tag==0x48574454);
    Gralloc1 *g=(Gralloc1*)d;
    uint32_t n=10;
    g->get_caps(g,&n,NULL);
    assert(!n && !g->get_fn(g,0));
    assert(g->get_fn(g,0x1000)==(Fn)perform);
    assert(perform(g,2)==UNSUPPORTED);
    assert(!d->close(d));
}
