// A single-device app-local Vulkan dispatch path for the Go hello_xr test.
// This is not a system loader. Never mix its handles with stock libvulkan.
#define VK_USE_PLATFORM_ANDROID_KHR 1
#include "go_marlin.h"
#include "../../hal.h"
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../shared.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "GoMarlin", __VA_ARGS__)
#define AS_FN(f) ((PFN_vkVoidFunction)(f))
static pthread_once_t once=PTHREAD_ONCE_INIT;
static Driver *hal;
static void *bridge;
static VkInstance instance;
static VkDevice device;
static PFN_vkGetDeviceProcAddr gdpa;
static int (*prepare)(GoAHB *);

static void initialize(void) {
    void *h=dlopen("libmarlin.so", RTLD_LOCAL|RTLD_NOW);
    if (!h) { LOG("Cannot open private HAL: %s",dlerror()); return; }
    const Module *m=dlsym(h,"HMI");
    if (!m || m->tag!=0x48574d54 || !m->id || strcmp(m->id,"vulkan") ||
        !m->methods || !m->methods->open) return;
    bridge=dlopen("libnativewindow.so",RTLD_LOCAL|RTLD_NOW);
    if (!bridge) return;
    prepare=(int (*)(GoAHB *))dlsym(bridge,"go_prepare_marlin");
    if (!prepare) return;
    Device *d=NULL;
    if (m->methods->open(m,"vk0",&d) || !d || d->tag!=0x48574454) return;
    Driver *driver=(Driver*)d;
    if (!driver->get || !driver->create || !driver->enumerate) return;
    PFN_vkEnumerateInstanceVersion ver=(PFN_vkEnumerateInstanceVersion)
        driver->get(VK_NULL_HANDLE,"vkEnumerateInstanceVersion");
    uint32_t api=0;
    if (!ver || ver(&api)!=VK_SUCCESS || api!=VK_MAKE_VERSION(1,1,87)) return;
    hal=driver;
    LOG("Private Pixel XL HAL ready, Vulkan 1.1.87");
}

static PFN_vkVoidFunction instance_fn(const char *name) {
    PFN_vkVoidFunction f=hal && instance ? hal->get(instance,name) : NULL;
    if (!f) { LOG("Missing instance function %s",name); abort(); }
    return f;
}
static PFN_vkVoidFunction device_fn(const char *name) {
    PFN_vkVoidFunction f=gdpa && device ? gdpa(device,name) : NULL;
    if (!f) { LOG("Missing device function %s",name); abort(); }
    return f;
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(
        const char *layer,uint32_t *count,VkExtensionProperties *items) {
    pthread_once(&once,initialize);
    return hal ? hal->enumerate(layer,count,items) : VK_ERROR_INITIALIZATION_FAILED;
}
VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(
        uint32_t *count,VkLayerProperties *items) {
    (void)items;
    *count=0;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo *info,
        const VkAllocationCallbacks *callbacks,VkInstance *out) {
    pthread_once(&once,initialize);
    if (!hal || instance) return VK_ERROR_INITIALIZATION_FAILED;
    if (info->enabledLayerCount) return VK_ERROR_LAYER_NOT_PRESENT;
    VkInstanceCreateInfo ci=*info;
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO};
    if (ci.pApplicationInfo) app=*ci.pApplicationInfo;
    // AHB import in this experiment requires the Vulkan 1.1 core dependencies.
    if (app.apiVersion<VK_API_VERSION_1_1) app.apiVersion=VK_API_VERSION_1_1;
    ci.pApplicationInfo=&app;
    VkResult r=hal->create(&ci,callbacks,out);
    if (r==VK_SUCCESS) {
        instance=*out;
        gdpa=(PFN_vkGetDeviceProcAddr)instance_fn("vkGetDeviceProcAddr");
    }
    LOG("create instance result=%d api=%x",r,app.apiVersion);
    return r;
}
VKAPI_ATTR void VKAPI_CALL vkDestroyInstance(VkInstance i,const VkAllocationCallbacks *a) {
    if (!i) return;
    ((PFN_vkDestroyInstance)instance_fn("vkDestroyInstance"))(i,a);
    instance=NULL;
    gdpa=NULL;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice gpu,
        const VkDeviceCreateInfo *info,const VkAllocationCallbacks *callbacks,VkDevice *out) {
    if (!instance || device || info->enabledExtensionCount>128) return VK_ERROR_INITIALIZATION_FAILED;
    VkDeviceCreateInfo ci=*info;
    const char *names[130];
    const char *need[]={VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
                        VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME};
    for (unsigned i=0;i<ci.enabledExtensionCount;i++) names[i]=ci.ppEnabledExtensionNames[i];
    for (unsigned j=0;j<2;j++) {
        unsigned i=0;
        while (i<ci.enabledExtensionCount && strcmp(names[i],need[j])) ++i;
        if (i==ci.enabledExtensionCount) names[ci.enabledExtensionCount++]=need[j];
    }
    ci.ppEnabledExtensionNames=names;
    PFN_vkCreateDevice create=(PFN_vkCreateDevice)instance_fn("vkCreateDevice");
    VkResult r=create(gpu,&ci,callbacks,out);
    if (r==VK_SUCCESS) device=*out;
    LOG("create device result=%d extensions=%u",r,ci.enabledExtensionCount);
    return r;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice d,const VkAllocationCallbacks *a) {
    if (!d) return;
    ((PFN_vkDestroyDevice)device_fn("vkDestroyDevice"))(d,a);
    device=NULL;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice d,const char *name) {
    if (!strcmp(name,"vkDestroyDevice")) return AS_FN(vkDestroyDevice);
    if (!strcmp(name,"vkGetDeviceProcAddr")) return AS_FN(vkGetDeviceProcAddr);
    return gdpa ? gdpa(d,name) : NULL;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL go_marlin_get(VkInstance i,const char *name) {
    pthread_once(&once,initialize);
    if (!hal || !name) return NULL;
#define MAP(f) if (!strcmp(name,#f)) return AS_FN(f)
    MAP(vkGetInstanceProcAddr);
    MAP(vkCreateInstance);
    MAP(vkEnumerateInstanceExtensionProperties);
    MAP(vkEnumerateInstanceLayerProperties);
    if (i) {
        MAP(vkDestroyInstance);
        MAP(vkCreateDevice);
        MAP(vkGetDeviceProcAddr);
        MAP(vkDestroyDevice);
    }
#undef MAP
    return hal->get(i,name);
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance i,const char *name) {
    return go_marlin_get(i,name);
}

#include "entry.c"

void go_marlin_destroy(VkInstance i,VkDevice d,EGLDisplay display,GoMarlinImage *out) {
    if (!out || i!=instance || d!=device) return;
    if (out->egl) {
        PFNEGLDESTROYIMAGEKHRPROC destroy=(PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
        if (destroy && !destroy(display,out->egl)) LOG("eglDestroyImageKHR failed %#x",eglGetError());
    }
    if (out->image) vkDestroyImage(d,out->image,NULL);
    if (out->memory) vkFreeMemory(d,out->memory,NULL);
    if (out->storage) share_dec((GoBase*)out->storage);
    *out=(GoMarlinImage){0};
}

int go_marlin_image(VkInstance i,VkDevice d,EGLDisplay display,uint32_t w,uint32_t h,
                    VkImageUsageFlags usage,GoMarlinImage *out) {
    if (!out || !display || !i || !d || i!=instance || d!=device ||
        w!=1024 || h!=1024 || !(usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        LOG("Unusable swapchain instance=%d device=%d size=%ux%u usage=%x",
            i==instance,d==device,w,h,usage);
        return -1;
    }
    *out=(GoMarlinImage){0};
    PFNEGLCREATEIMAGEKHRPROC create=(PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID props_fn=
        (PFN_vkGetAndroidHardwareBufferPropertiesANDROID)gdpa(d,"vkGetAndroidHardwareBufferPropertiesANDROID");
    if (!create || !props_fn || !eglGetProcAddress("eglDestroyImageKHR")) return -1;
    GoShared *s=share_allocate(bridge,w,h);
    if (!s) return -1;
    out->storage=s;
    if (prepare(s->buffer)) goto fail;
    VkAndroidHardwareBufferFormatPropertiesANDROID fmt={
        .sType=VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID};
    VkAndroidHardwareBufferPropertiesANDROID props={
        .sType=VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID,.pNext=&fmt};
#define VK_TRY(x) do { VkResult r=(x); if (r!=VK_SUCCESS) { LOG(#x " failed %d",r); goto fail; } } while (0)
    VK_TRY(props_fn(d,s->buffer,&props));
    if (fmt.format!=VK_FORMAT_R8G8B8A8_UNORM || !props.memoryTypeBits ||
        props.allocationSize < (uint64_t)w*h*4) goto fail;
    VkExternalMemoryImageCreateInfo external={.sType=VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID};
    VkImageCreateInfo ci={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.pNext=&external,
        .imageType=VK_IMAGE_TYPE_2D,.format=fmt.format,.extent={w,h,1},.mipLevels=1,.arrayLayers=1,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,.usage=usage,
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED};
    VK_TRY(vkCreateImage(d,&ci,NULL,&out->image));
    VkMemoryDedicatedAllocateInfo dedicated={.sType=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .image=out->image};
    VkImportAndroidHardwareBufferInfoANDROID imported={
        .sType=VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
        .pNext=&dedicated,.buffer=s->buffer};
    VkMemoryAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.pNext=&imported,
        .allocationSize=props.allocationSize,.memoryTypeIndex=(uint32_t)__builtin_ctz(props.memoryTypeBits)};
    VK_TRY(vkAllocateMemory(d,&alloc,NULL,&out->memory));
    VK_TRY(vkBindImageMemory(d,out->image,out->memory,0));
#undef VK_TRY
    out->egl=create(display,EGL_NO_CONTEXT,EGL_NATIVE_BUFFER_ANDROID,&s->native,NULL);
    if (!out->egl) { LOG("EGL image import %#x",eglGetError()); goto fail; }
    LOG("shared allocation %ux%u bytes=%llu",w,h,(unsigned long long)props.allocationSize);
    return 0;
fail:
    go_marlin_destroy(i,d,display,out);
    return -1;
}
