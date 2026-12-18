#include <android/log.h>
#include <jni.h>
#include <stdio.h>
#define printf(...) __android_log_print(ANDROID_LOG_INFO, "GoMarlin",__VA_ARGS__)
#define fprintf(file,...) __android_log_print(ANDROID_LOG_INFO,"GoMarlin",__VA_ARGS__)
#define puts(...) __android_log_print(ANDROID_LOG_INFO,"GoMarlin","%s",__VA_ARGS__)
#define VK_USE_PLATFORM_ANDROID_KHR 1
#define main unused_main
#include "probe.c"
#undef main
#include "share.h"
JNIEXPORT jint JNICALL Java_org_gorevival_marlin_Main_verify(JNIEnv *env,jclass klass) {
    (void)env;(void)klass;
    void *h=dlopen("libmarlin.so",RTLD_LOCAL|RTLD_NOW);
    if(!h) {printf("driver=%s",dlerror());return 1;}
    const Module *m=dlsym(h,"HMI");
    if(!m || !m->id || strcmp(m->id,"vulkan")) return 2;
    void *bridge=dlopen("libnativewindow.so",RTLD_LOCAL|RTLD_NOW);
    if(!bridge) {printf("bridge=%s",dlerror());return 3;}
    Device *dev=NULL;
    if(m->methods->open(m,"vk0",&dev) || !dev) return 4;
    Driver *driver=(Driver*)dev;
    PFN_vkEnumerateInstanceVersion ver=(PFN_vkEnumerateInstanceVersion)driver->get(NULL,"vkEnumerateInstanceVersion");
    uint32_t api=0;
    int ret=ver?ver(&api):-100;
    printf("instance r=%d api=%x",ret,api);
    if(ret) return 5;
    ret=share_size(driver,bridge,1024,1024,1);
    printf("sharing rc=%d",ret);
    return ret;
}
