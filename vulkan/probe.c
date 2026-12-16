// Process-local Vulkan probe for Android 7.1.1. No window, root or system modifications.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

#define REQUIRE(test, msg) do { if (!(test)) { fprintf(stderr, "%s\n", msg); return 1; } } while (0)
#define CHECK(expr) do { VkResult r_ = (expr); if (r_ != VK_SUCCESS) { \
    fprintf(stderr, "%s: VkResult %d\n", #expr, r_); return 1; } } while (0)
#define LOAD(fn) PFN_##fn fn = (PFN_##fn)get(instance, #fn); REQUIRE(fn, "Missing " #fn)

static int has(const VkExtensionProperties *list, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; i++) if (!strcmp(list[i].extensionName, name)) return 1;
    return 0;
}

static int probe(PFN_vkEnumerateInstanceExtensionProperties enumerate,
                 PFN_vkCreateInstance create, PFN_vkGetInstanceProcAddr get) {
    REQUIRE(enumerate && create && get, "Missing Vulkan entry points");
    VkExtensionProperties extensions[512];
    uint32_t n = 512;
    CHECK(enumerate(NULL, &n, extensions));
    const char *query = VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME;
    int properties2 = has(extensions, n, query);
    printf("instance.%s=%d\n", query, properties2);
    VkApplicationInfo app = {.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
                              .pApplicationName="go-vulkan", .apiVersion=VK_API_VERSION_1_0};
    VkInstanceCreateInfo info = {.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo=&app,
        .enabledExtensionCount=properties2, .ppEnabledExtensionNames=&query};
    VkInstance instance;
    CHECK(create(&info, NULL, &instance));
    LOAD(vkDestroyInstance);
    LOAD(vkEnumeratePhysicalDevices);
    LOAD(vkGetPhysicalDeviceProperties);
    LOAD(vkEnumerateDeviceExtensionProperties);
    LOAD(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD(vkCreateDevice);
    LOAD(vkDestroyDevice);
    LOAD(vkCreateRenderPass);
    LOAD(vkDestroyRenderPass);
    VkPhysicalDevice gpu;
    n = 1;
    CHECK(vkEnumeratePhysicalDevices(instance, &n, &gpu));
    REQUIRE(n == 1, "Expected one GPU");
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(gpu, &p);
    printf("gpu=%s vendor=0x%x device=0x%x api=%u.%u.%u driver=0x%08x\n",
           p.deviceName, p.vendorID, p.deviceID, VK_VERSION_MAJOR(p.apiVersion),
           VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion), p.driverVersion);
    n = 512;
    CHECK(vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, extensions));
    for (uint32_t i = 0; i < n; i++) printf("device.%s=%u\n", extensions[i].extensionName,
                                            extensions[i].specVersion);
    const char *mv = VK_KHR_MULTIVIEW_EXTENSION_NAME;
    int multiview = has(extensions, n, mv);
    int density = has(extensions, n, VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME);
    printf("advertised.multiview=%d advertised.density_map=%d\n", multiview, density);
    VkPhysicalDeviceMultiviewFeatures m = {.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT d = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT};
    if (properties2 && (multiview || density)) {
        LOAD(vkGetPhysicalDeviceFeatures2KHR);
        VkPhysicalDeviceFeatures2 features = {.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        if (density) features.pNext = &d;
        if (multiview) { m.pNext = features.pNext; features.pNext = &m; }
        vkGetPhysicalDeviceFeatures2KHR(gpu, &features);
        printf("feature.multiview=%u feature.fragmentDensityMap=%u\n", m.multiview, d.fragmentDensityMap);
    } else {
        puts("feature.query=unavailable");
    }
    VkQueueFamilyProperties queues[32];
    n = 32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, queues);
    uint32_t family = 0;
    while (family < n && !(queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) family++;
    REQUIRE(family < n, "No graphics queue");
    float priority = 1;
    VkDeviceQueueCreateInfo q = {.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family, .queueCount=1, .pQueuePriorities=&priority};
    // A 1.0 loader can hide properties2. Don't treat an unqueried feature as supported.
    VkPhysicalDeviceMultiviewFeatures enable = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .multiview=VK_TRUE};
    VkDeviceCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext=m.multiview ? &enable : NULL, .queueCreateInfoCount=1, .pQueueCreateInfos=&q,
        .enabledExtensionCount=m.multiview ? 1u : 0u, .ppEnabledExtensionNames=&mv};
    VkDevice dev;
    CHECK(vkCreateDevice(gpu, &ci, NULL, &dev));
    uint32_t mask = 3; // both eyes
    VkRenderPassMultiviewCreateInfo views = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
        .subpassCount=1, .pViewMasks=&mask};
    VkSubpassDescription sub = {.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS};
    VkRenderPassCreateInfo rp = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .pNext=m.multiview ? &views : NULL, .subpassCount=1, .pSubpasses=&sub};
    VkRenderPass pass;
    CHECK(vkCreateRenderPass(dev, &rp, NULL, &pass));
    printf("render_pass.created=%s\n", m.multiview ? "two-view" : "single-view");
    vkDestroyRenderPass(dev, pass, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    REQUIRE(argc == 1 || (argc == 2 && argv[1][0] == '/'), "usage: vk-probe [/absolute/path/to/vulkan.HAL.so]");
    const char *path = argc == 2 ? argv[1] : "libvulkan.so";
    REQUIRE(argc == 1 || geteuid() != 0, "Run direct HAL tests as adb shell, not root");
    printf("path=%s bits=%zu\n", path, 8 * sizeof(void *));
    void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    REQUIRE(handle, dlerror());
    if (argc == 1) {
        return probe((PFN_vkEnumerateInstanceExtensionProperties)dlsym(handle, "vkEnumerateInstanceExtensionProperties"),
                     (PFN_vkCreateInstance)dlsym(handle, "vkCreateInstance"),
                     (PFN_vkGetInstanceProcAddr)dlsym(handle, "vkGetInstanceProcAddr"));
    }
    const Module *module = dlsym(handle, "HMI");
    REQUIRE(module && module->tag == 0x48574d54 && module->id && !strcmp(module->id, "vulkan")
            && module->methods && module->methods->open, "Invalid Vulkan HAL module");
    Device *device = NULL;
    REQUIRE(!module->methods->open(module, "vk0", &device) && device && device->tag == 0x48574454,
            "HAL failed to open vk0");
    Driver *driver = (Driver *)device;
    return probe(driver->enumerate, driver->create, driver->get);
}
