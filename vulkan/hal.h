#pragma once
// NDK doesn't ship the private HAL headers. Prefixes from AOSP android-7.1.1_r1
// hardware/libhardware/include/hardware/hardware.h and
// frameworks/native/vulkan/include/hardware/hwvulkan.h (vk0).
typedef struct Module Module;
typedef struct Device Device;
typedef struct { int (*open)(const Module *, const char *, Device **); } Methods;
struct Module {
    uint32_t tag;
    uint16_t api, hal;
    const char *id, *name, *author;
    const Methods *methods;
};
struct Device {
    uint32_t tag, version;
    Module *module;
    uintptr_t reserved[12];
    int (*close)(Device *);
};
typedef struct {
    Device base;
    PFN_vkEnumerateInstanceExtensionProperties enumerate;
    PFN_vkCreateInstance create;
    PFN_vkGetInstanceProcAddr get;
} Driver;
