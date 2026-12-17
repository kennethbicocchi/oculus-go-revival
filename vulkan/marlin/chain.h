// Minimal v1 loader-layer chain, one API instance and one device per process.
// No driver dispatch pointers or system loader settings are modified.
#include <vulkan/vk_layer.h>
static Driver *chain_driver;
static PFN_vkCreateDevice chain_create_device;
static PFN_vkGetDeviceProcAddr chain_gdpa;
static PFN_vkGetInstanceProcAddr layer_gipa;
static PFN_vkGetDeviceProcAddr layer_gdpa;

static VKAPI_ATTR VkResult VKAPI_CALL terminal_instance(const VkInstanceCreateInfo *ci,
        const VkAllocationCallbacks *allocator, VkInstance *instance) {
    VkInstanceCreateInfo next = *ci;
    const VkBaseInStructure *p = next.pNext;
    while (p && p->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO) p = p->pNext;
    next.pNext = p;
    VkResult r = chain_driver->create(&next, allocator, instance);
    if (r == VK_SUCCESS) {
        chain_create_device = (PFN_vkCreateDevice)chain_driver->get(*instance, "vkCreateDevice");
        chain_gdpa = (PFN_vkGetDeviceProcAddr)chain_driver->get(*instance, "vkGetDeviceProcAddr");
    }
    return r;
}
static VKAPI_ATTR VkResult VKAPI_CALL terminal_device(VkPhysicalDevice gpu,
        const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *allocator, VkDevice *dev) {
    if (!chain_create_device) return VK_ERROR_INITIALIZATION_FAILED;
    VkDeviceCreateInfo next = *ci;
    const VkBaseInStructure *p = next.pNext;
    while (p && p->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) p = p->pNext;
    next.pNext = p;
    return chain_create_device(gpu, &next, allocator, dev);
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL terminal_gipa(VkInstance instance, const char *name) {
    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)terminal_gipa;
    if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)terminal_instance;
    if (!strcmp(name, "vkCreateDevice")) return (PFN_vkVoidFunction)terminal_device;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)chain_gdpa;
    return chain_driver->get(instance, name);
}

static int open_layer(Driver *driver, const char *dir, const VkInstanceCreateInfo *ci,
                      VkInstance *instance) {
    void *lib = load(dir, "libVkLayer_go_mv.so");
    REQUIRE(lib, "Cannot open test layer");
    chain_driver = driver;
    layer_gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    layer_gdpa = (PFN_vkGetDeviceProcAddr)dlsym(lib, "vkGetDeviceProcAddr");
    REQUIRE(layer_gipa && layer_gdpa, "Missing layer v1 dispatch exports");
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)layer_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    REQUIRE(create, "Missing layer vkCreateInstance");
    VkLayerInstanceLink next = {.pfnNextGetInstanceProcAddr=terminal_gipa};
    VkLayerInstanceCreateInfo link = {.sType=VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO,
        .pNext=ci->pNext, .function=VK_LAYER_LINK_INFO, .u.pLayerInfo=&next};
    VkInstanceCreateInfo top = *ci;
    top.pNext = &link;
    CHECK(create(&top, NULL, instance));
    REQUIRE(chain_create_device && chain_gdpa, "Layer did not call through to driver");
    printf("layer.interface=1 instance_link_consumed=%u\n", link.u.pLayerInfo == NULL);
    return 0;
}
static int open_layer_device(PFN_vkCreateDevice create, VkPhysicalDevice gpu,
                             const VkDeviceCreateInfo *ci, VkDevice *dev) {
    VkLayerDeviceLink next = {
        .pfnNextGetInstanceProcAddr=terminal_gipa, .pfnNextGetDeviceProcAddr=chain_gdpa};
    VkLayerDeviceCreateInfo link = {.sType=VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO,
        .pNext=ci->pNext, .function=VK_LAYER_LINK_INFO, .u.pLayerInfo=&next};
    VkDeviceCreateInfo top = *ci;
    top.pNext = &link;
    CHECK(create(gpu, &top, NULL, dev));
    const char *rp = "vkCreateRenderPass";
    const char *begin = "vkCmdBeginRenderPass";
    printf("layer.device_link_consumed=%u render_pass_hook=%u begin_hook=%u\n",
           link.u.pLayerInfo == NULL, layer_gdpa(*dev, rp) != chain_gdpa(*dev, rp),
           layer_gdpa(*dev, begin) != chain_gdpa(*dev, begin));
    return 0;
}
