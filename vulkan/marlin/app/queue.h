// On API 25 app linkers cannot import private libhardware. Allocate a
// framework-owned gralloc buffer through a private one-image BufferQueue.
// Neither queue a consumer frame nor lock the pixel data on the CPU.
#if defined(__ANDROID__)
#include <android/log.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "GoMarlin", __VA_ARGS__)
#else
#define LOG(...) ((void)0)
#endif
// Declare only these three API 24 functions. Newer NDK headers also
// declare AHardwareBuffer, unavailable until API 26.
typedef struct AImageReader AImageReader;
typedef struct ANativeWindow ANativeWindow;
extern int AImageReader_new(int,int,int,int,AImageReader **);
extern int AImageReader_getWindow(AImageReader *,ANativeWindow **);
extern void AImageReader_delete(AImageReader *);
#include <unistd.h>
#include <dlfcn.h>
// The Android 7.1 system has no atrace_end_body export. Tracing is off
// for the private HAL. This function is local to its bridge library.
void atrace_end_body(void) {}

typedef struct {
    int magic,version;
    void *reserved[4], *inc, *dec;
} AppBase;
typedef struct {
    AppBase base;
    int width,height,stride,format,usage;
    void *reserved[2];
    Handle handle;
    void *proc[8];
} AppNative;
typedef struct {
    AppBase base;
    uint32_t flags;
    int min,max;
    float xdpi,ydpi;
    intptr_t oem[4];
    void *swap,*deqold,*lockold,*qold,*query;
    int (*perform)(ANativeWindow *, int, ...);
    void *cancelold;
    int (*dequeue)(ANativeWindow *, AppNative **, int *);
    void *queue;
    int (*cancel)(ANativeWindow *, AppNative *, int);
} AppWindow;
_Static_assert(sizeof(AppNative)==168 && offsetof(AppNative,handle)==96, "app native ABI");
_Static_assert(sizeof(AppWindow)==192 && offsetof(AppWindow,perform)==152, "app window ABI");
// Android 7.1.1 system/window.h. These operations use the ABI above.
enum { CONNECT = 13, DISCONNECT = 14, USAGE = 0, SET_FORMAT = 9, API_EGL = 1 };
enum { YUV_420_888 = 35, RGBA_8888 = 1 };
typedef struct Queue {
    AImageReader *reader;
    ANativeWindow *window;
    AppNative *native;
    struct Queue *next;
} Queue;
static Queue *queues;
static pthread_mutex_t protect = PTHREAD_MUTEX_INITIALIZER;
static int allocate(int w,int h,int format,int usage,Handle *handle,int *stride) {
    if (w!=1024 || h!=1024 || usage!=0x300 || format!=RGBA_8888) return -ENOTSUP;
    Queue *q = calloc(1,sizeof(*q));
    if (!q) return -ENOMEM;
    AppWindow *v=NULL;
    int connected=0, fence=-1;
    // Android 7.1.1 NdkImageReader only permits YUV, JPEG, RAW and
    // depth formats. Use it solely to own the queue. The producer sets
    // RGBA before the first allocation. No YUV image is ever delivered.
    int r=AImageReader_new(w,h,YUV_420_888,1,&q->reader);
    if (r || !q->reader) goto fail;
    r=AImageReader_getWindow(q->reader,&q->window);
    if (r || !q->window) goto fail;
    v=(AppWindow*)q->window;
    LOG("window abi=%x/%d", v->base.magic,v->base.version);
    if (v->base.magic!=0x5f776e64 || v->base.version!=sizeof(*v) ||
        !v->perform || !v->dequeue || !v->cancel) goto fail;
    r=v->perform(q->window,CONNECT,API_EGL);
    if(r) goto fail;
    connected=1;
    r=v->perform(q->window,SET_FORMAT,format);
    if(r) goto fail;
    r=v->perform(q->window,USAGE,usage);
    if (r) goto fail;
    r=v->dequeue(q->window,&q->native,&fence);
    if (r || !q->native || fence>=0) goto fail;
    AppNative *n=q->native;
    LOG("buffer abi=%x/%d w=%d h=%d stride=%d fmt=%d usage=%x",n->base.magic,n->base.version,
        n->width,n->height,n->stride,n->format,n->usage);
    if (n->base.magic!=0x5f626672 || n->base.version!=sizeof(*n) ||
        n->width!=w || n->height!=h || n->stride!=1280 || n->format!=format ||
        n->usage!=0x303 || !n->handle) goto fail;
    *handle=n->handle;
    *stride=n->stride;
    pthread_mutex_lock(&protect);
    q->next=queues;
    queues=q;
    pthread_mutex_unlock(&protect);
    return 0;
fail:
    LOG("app allocation failed r=%d connected=%d fence=%d",r,connected,fence);
    if(connected) {
        if(q->native) v->cancel(q->window,q->native,fence);
        v->perform(q->window,DISCONNECT,API_EGL);
    }
    if(q->reader) AImageReader_delete(q->reader);
    free(q);
    return -ENODEV;
}
static int dispose(Handle h) {
    pthread_mutex_lock(&protect);
    Queue **at=&queues;
    while(*at && (*at)->native->handle!=h) at=&(*at)->next;
    Queue *q=*at;
    if (q) *at=q->next;
    pthread_mutex_unlock(&protect);
    if(!q) return -ENOENT;
    AppWindow *v=(AppWindow*)q->window;
    int rc=v->cancel(q->window,q->native,-1);
    int rd=v->perform(q->window,DISCONNECT,API_EGL);
    if(rc || rd) LOG("buffer teardown cancel=%d disconnect=%d",rc,rd);
    AImageReader_delete(q->reader);
    free(q);
    return 0;
}
