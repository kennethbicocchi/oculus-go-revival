// Host-only Vulkan 1.0 test double. Export the three loader entry points and
// verify what the probe asks for, independently of its printed conclusions.
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define INSTANCE ((VkInstance)(uintptr_t)1)
#define GPU ((VkPhysicalDevice)(uintptr_t)2)
#define DEVICE ((VkDevice)(uintptr_t)3)
#define PASS ((VkRenderPass)(uintptr_t)4)

static int scenario(const char *name) { return !strcmp(getenv("PROBE_TEST"), name); }
static int properties2(void) { return !scenario("no-properties2"); }
static int multiview(void) { return !scenario("none") && !scenario("density-only"); }
static int density(void) { return !scenario("none") && !scenario("multiview-only"); }
static int enabled(void) { return properties2() && multiview() && !scenario("disabled"); }

VkResult vkEnumerateInstanceExtensionProperties(const char *layer, uint32_t *n, VkExtensionProperties *out) {
    assert(!layer && *n >= 1);
    *n = properties2();
    if (*n) out[0] = (VkExtensionProperties){VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME, 1};
    return VK_SUCCESS;
}

VkResult vkCreateInstance(const VkInstanceCreateInfo *info, const VkAllocationCallbacks *a, VkInstance *out) {
    assert(!a && info->pApplicationInfo->apiVersion == VK_API_VERSION_1_0);
    assert(info->enabledExtensionCount == (uint32_t)properties2());
    if (properties2())
        assert(!strcmp(info->ppEnabledExtensionNames[0], VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME));
    *out = INSTANCE;
    return VK_SUCCESS;
}

VkResult vkEnumeratePhysicalDevices(VkInstance instance, uint32_t *n, VkPhysicalDevice *out) {
    assert(instance == INSTANCE && *n >= 1);
    *n = scenario("no-gpu") ? 0 : 1;
    if (*n) out[0] = GPU;
    return VK_SUCCESS;
}

void vkGetPhysicalDeviceProperties(VkPhysicalDevice gpu, VkPhysicalDeviceProperties *out) {
    assert(gpu == GPU);
    *out = (VkPhysicalDeviceProperties){.apiVersion=VK_API_VERSION_1_0, .deviceName="Mock GPU"};
}

VkResult vkEnumerateDeviceExtensionProperties(VkPhysicalDevice gpu, const char *layer, uint32_t *n,
                                              VkExtensionProperties *out) {
    assert(gpu == GPU && !layer && *n >= 2);
    *n = 0;
    if (density()) out[(*n)++] = (VkExtensionProperties){VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME, 2};
    if (multiview()) out[(*n)++] = (VkExtensionProperties){VK_KHR_MULTIVIEW_EXTENSION_NAME, 1};
    return VK_SUCCESS;
}

void vkGetPhysicalDeviceFeatures2KHR(VkPhysicalDevice gpu, VkPhysicalDeviceFeatures2 *features) {
    assert(gpu == GPU && properties2() && (multiview() || density()));
    assert(features->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    int seen_mv = 0, seen_density = 0;
    for (VkBaseOutStructure *p = features->pNext; p; p = p->pNext) {
        if (p->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES) {
            assert(!seen_mv);
            seen_mv = 1;
            ((VkPhysicalDeviceMultiviewFeatures *)p)->multiview = enabled();
        } else {
            assert(p->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT);
            assert(!seen_density);
            seen_density = 1;
            ((VkPhysicalDeviceFragmentDensityMapFeaturesEXT *)p)->fragmentDensityMap = !scenario("disabled");
        }
    }
    assert(seen_mv == multiview() && seen_density == density());
}

void vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice gpu, uint32_t *n, VkQueueFamilyProperties *out) {
    assert(gpu == GPU && *n >= 2);
    *n = scenario("no-graphics") ? 1 : 2;
    out[0] = (VkQueueFamilyProperties){.queueFlags=VK_QUEUE_TRANSFER_BIT, .queueCount=1};
    if (*n == 2) out[1] = (VkQueueFamilyProperties){.queueFlags=VK_QUEUE_GRAPHICS_BIT, .queueCount=1};
}

VkResult vkCreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info,
                        const VkAllocationCallbacks *a, VkDevice *out) {
    assert(gpu == GPU && !a && info->queueCreateInfoCount == 1);
    assert(info->pQueueCreateInfos->queueFamilyIndex == 1);
    assert(info->enabledExtensionCount == (uint32_t)enabled());
    const VkPhysicalDeviceMultiviewFeatures *mv = info->pNext;
    if (enabled()) {
        assert(!strcmp(info->ppEnabledExtensionNames[0], VK_KHR_MULTIVIEW_EXTENSION_NAME));
        assert(mv && mv->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES);
        assert(mv->multiview && !mv->pNext);
    } else assert(!mv);
    *out = DEVICE;
    return VK_SUCCESS;
}

VkResult vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo *info,
                            const VkAllocationCallbacks *a, VkRenderPass *out) {
    assert(device == DEVICE && !a && info->subpassCount == 1);
    const VkRenderPassMultiviewCreateInfo *views = info->pNext;
    if (enabled()) {
        assert(views && views->sType == VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO);
        assert(views->subpassCount == 1 && views->pViewMasks[0] == 3);
    } else assert(!views);
    if (scenario("pass-error")) return VK_ERROR_INITIALIZATION_FAILED;
    *out = PASS;
    return VK_SUCCESS;
}

void vkDestroyRenderPass(VkDevice device, VkRenderPass pass, const VkAllocationCallbacks *a) {
    assert(device == DEVICE && pass == PASS && !a);
}
void vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *a) { assert(device == DEVICE && !a); }
void vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *a) { assert(instance == INSTANCE && !a); }

PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char *name) {
    assert(instance == INSTANCE);
    if (scenario("missing-symbol") && !strcmp(name, "vkGetPhysicalDeviceFeatures2KHR")) return NULL;
#define ENTRY(fn) if (!strcmp(name, #fn)) return (PFN_vkVoidFunction)fn
    ENTRY(vkGetPhysicalDeviceFeatures2KHR);
    ENTRY(vkDestroyInstance);
    ENTRY(vkEnumeratePhysicalDevices);
    ENTRY(vkGetPhysicalDeviceProperties);
    ENTRY(vkEnumerateDeviceExtensionProperties);
    ENTRY(vkGetPhysicalDeviceQueueFamilyProperties);
    ENTRY(vkCreateDevice);
    ENTRY(vkDestroyDevice);
    ENTRY(vkCreateRenderPass);
    ENTRY(vkDestroyRenderPass);
    return NULL;
}

// Independent Android vk0 ABI fixture, also exposed by this same test library.
struct Hardware {
    uint32_t tag, version;
    void *module;
    uintptr_t reserved[12];
    int (*close)(struct Hardware *);
};
struct HardwareModule;
struct Methods { int (*open)(const struct HardwareModule *, const char *, struct Hardware **); };
struct HardwareModule {
    uint32_t tag;
    uint16_t api, hal;
    const char *id, *name, *author;
    struct Methods *methods;
};

static int open_device(const struct HardwareModule *module, const char *id, struct Hardware **device) {
    assert(!strcmp(module->id, "vulkan") && !strcmp(id, "vk0"));
    static struct {
        struct Hardware common;
        PFN_vkEnumerateInstanceExtensionProperties enumerate;
        PFN_vkCreateInstance create;
        PFN_vkGetInstanceProcAddr get;
    } driver = {{.tag=0x48574454, .version=0x10000}, vkEnumerateInstanceExtensionProperties,
                vkCreateInstance, vkGetInstanceProcAddr};
    *device = &driver.common;
    return scenario("open-error") ? -1 : 0;
}

static struct Methods methods = {open_device};
struct HardwareModule HMI = {.tag=0x48574d54, .api=1, .hal=0x100, .id="vulkan", .methods=&methods};
