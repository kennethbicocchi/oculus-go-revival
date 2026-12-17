// Exercise real lifetime code with an instrumented API 25 queue.
#include <assert.h>
#include <stdarg.h>
#define GO_APP_BUFFER 1
#include "../bridge.c"

typedef enum {
    OK, NO_READER, NO_WINDOW, UNKNOWN_WINDOW, CANNOT_CONNECT, BAD_FORMAT,
    BAD_USAGE, NO_BUFFER, HAS_FENCE, UNKNOWN_BUFFER, BAD_STRIDE,
    WRONG_USAGE, WRONG_FORMAT, BAD_HANDLE
} Failure;
static Failure fail_at;
static unsigned created,deleted,connected,disconnected,dequeued,cancelled;

struct AImageReader {
    AppWindow surface;
    AppNative buffer;
    GoLayout data;
    int state;
};

static int perform(ANativeWindow *w, int op, ...) {
    AImageReader *q=(AImageReader*)w;
    va_list args;
    va_start(args,op);
    int value=va_arg(args,int);
    va_end(args);
    switch(op) {
        case CONNECT:
            assert(value==API_EGL && !q->state);
            if (fail_at==CANNOT_CONNECT) return -EINVAL;
            connected++;
            q->state=1;
            break;
        case SET_FORMAT:
            assert(value==RGBA_8888 && q->state==1);
            if (fail_at==BAD_FORMAT) return -EINVAL;
            q->state=2;
            break;
        case USAGE:
            assert(value==0x300 && q->state==2);
            if (fail_at==BAD_USAGE) return -EINVAL;
            q->state=3;
            break;
        case DISCONNECT:
            assert(value==API_EGL && q->state>0 && q->state<4);
            disconnected++;
            q->state=0;
            break;
        default: assert(0);
    }
    return 0;
}

static int pull(ANativeWindow *w, AppNative **out, int *fence) {
    AImageReader *q=(AImageReader*)w;
    assert(q->state==3);
    if (fail_at==NO_BUFFER) return -ENODEV;
    q->state=4;
    q->data=(GoLayout){
        .header={12,2,17}, .fd=9, .meta=10, .magic=0x676d736d, .flags=0x4100288,
        .size=5242880, .width=1280, .height=1024, .format=1
    };
    if (fail_at==BAD_HANDLE) q->data.flags^=0x80;
    q->buffer=(AppNative){
        .base={.magic=0x5f626672,.version=sizeof(AppNative)},
        .width=1024,.height=1024,.stride=1280,.format=1,.usage=0x303,.handle=(Handle)&q->data
    };
    if (fail_at==UNKNOWN_BUFFER) q->buffer.base.version++;
    if (fail_at==BAD_STRIDE) q->buffer.stride=1024;
    if (fail_at==WRONG_USAGE) q->buffer.usage=0x103;
    if (fail_at==WRONG_FORMAT) q->buffer.format=2;
    *out=&q->buffer;
    *fence=fail_at==HAS_FENCE ? 20 : -1;
    dequeued++;
    return 0;
}

static int cancel(ANativeWindow *w, AppNative *n, int fence) {
    AImageReader *q=(AImageReader*)w;
    assert(n==&q->buffer && q->state==4 && fence==(fail_at==HAS_FENCE ? 20 : -1));
    cancelled++;
    q->state=3;
    return 0;
}

int AImageReader_new(int width,int height,int format,int count,AImageReader **out) {
    assert(width==1024 && height==1024 && format==YUV_420_888 && count==1);
    if (fail_at==NO_READER) return -EINVAL;
    AImageReader *q=calloc(1,sizeof(*q));
    assert(q);
    q->surface.base.magic=0x5f776e64;
    q->surface.base.version=sizeof(AppWindow);
    q->surface.perform=perform;
    q->surface.dequeue=pull;
    q->surface.cancel=cancel;
    *out=q;
    created++;
    return 0;
}
int AImageReader_getWindow(AImageReader *q, ANativeWindow **out) {
    if (fail_at==NO_WINDOW) return -EINVAL;
    if (fail_at==UNKNOWN_WINDOW) q->surface.base.magic=0;
    *out=(ANativeWindow*)&q->surface;
    return 0;
}
void AImageReader_delete(AImageReader *q) {
    assert(q && q->state==0);
    free(q);
    deleted++;
}

static void balanced(void) {
    assert(created==deleted && connected==disconnected && dequeued==cancelled);
    assert(!queues && !buffers);
}

int main(void) {
    Desc desc={.width=1024,.height=1024,.layers=1,.format=1,.usage=0x300};
    for (fail_at=NO_READER; fail_at<=BAD_HANDLE; ++fail_at) {
        Buffer *b=NULL;
        if (fail_at==BAD_HANDLE) {
            assert(!AHardwareBuffer_allocate(&desc,&b));
            assert(go_prepare_marlin(b)==-ENOTSUP);
            AHardwareBuffer_release(b);
        } else {
            assert(AHardwareBuffer_allocate(&desc,&b)<0 && !b);
        }
        balanced();
    }
    fail_at=OK;
    Buffer *images[6];
    for (int i=0;i<6;++i) {
        assert(!AHardwareBuffer_allocate(&desc,&images[i]));
        Handle original=AHardwareBuffer_getNativeHandle(images[i]);
        assert(original && !go_prepare_marlin(images[i]));
        const MarlinLayout *layout=(const MarlinLayout*)AHardwareBuffer_getNativeHandle(images[i]);
        assert((Handle)layout!=original && layout->fd==((const GoLayout*)original)->fd);
        assert(layout->requested_width==1024 && layout->width==1280 && layout->size==5242880);
        AHardwareBuffer_acquire(images[i]);
        AHardwareBuffer_release(images[i]);
        assert(dequeued-cancelled==(unsigned)i+1);
    }
    for(int i=0;i<6;++i) AHardwareBuffer_release(images[(i*5)%6]);
    balanced();
    puts("App queue error unwinding, ABI guards and six-image lifetime passed.");
}
