// Included by adapter.cpp after HyperXR, inside its anonymous namespace.
XrResult checkVK(XrInstance h, XrSystemId sys) {
    if (!asInstance(h)) return XR_ERROR_HANDLE_INVALID;
    return sys == SYSTEM_ID ? XR_SUCCESS : XR_ERROR_SYSTEM_INVALID;
}

XRAPI_ATTR XrResult XRAPI_CALL goRequirements(XrInstance h, XrSystemId id,
                                             XrGraphicsRequirementsVulkanKHR *p) {
    XrResult r = checkVK(h, id);
    if (XR_FAILED(r)) return r;
    if (!p || p->type != XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR) return XR_ERROR_VALIDATION_FAILURE;
    p->minApiVersionSupported = XR_MAKE_VERSION(1, 0, 0);
    p->maxApiVersionSupported = go_vk::path == go_vk::Path::Shared
        ? XR_MAKE_VERSION(1, 1, 87) : XR_MAKE_VERSION(1, 0, 87);
    asInstance(h)->gfxRequirementsQueried = true;
    return XR_SUCCESS;
}

template<bool Device>
XRAPI_ATTR XrResult XRAPI_CALL goExtensions(XrInstance h, XrSystemId id, uint32_t cap,
                                           uint32_t *count, char *names) {
    XrResult r = checkVK(h, id);
    if (XR_FAILED(r)) return r;
    if (!count || (cap && !names)) return XR_ERROR_VALIDATION_FAILURE;
    char buf[4096]{};
    if (!go_vk::extensions(Device, buf)) return XR_ERROR_RUNTIME_FAILURE;
    *count = strlen(buf) + 1;
    if (!cap) return XR_SUCCESS;
    if (cap < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    memcpy(names, buf, *count);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL goPhysicalDevice(XrInstance h, XrSystemId id,
                                              VkInstance inst, VkPhysicalDevice *out) {
    XrResult r = checkVK(h, id);
    if (XR_FAILED(r)) return r;
    if (!inst || !out) return XR_ERROR_VALIDATION_FAILURE;
    if (go_vk::instance && go_vk::instance != inst) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto enumerate = (PFN_vkEnumeratePhysicalDevices)go_vk::get(inst, "vkEnumeratePhysicalDevices");
    auto query = (PFN_vkGetPhysicalDeviceProperties)go_vk::get(inst, "vkGetPhysicalDeviceProperties");
    uint32_t n = 1;
    if (!enumerate || !query || enumerate(inst, &n, out) != VK_SUCCESS || n != 1)
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    VkPhysicalDeviceProperties props{};
    query(*out, &props);
    __android_log_print(ANDROID_LOG_INFO, "PacificXR", "Vulkan %u.%u.%u %s driver=%#x",
        VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
        VK_VERSION_PATCH(props.apiVersion), props.deviceName, props.driverVersion);
    go_vk::instance = inst;
    go_vk::physical = *out;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL goPhysicalDevice2(XrInstance h, const XrVulkanGraphicsDeviceGetInfoKHR *p,
                                               VkPhysicalDevice *out) {
    if (!p || p->type != XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR) return XR_ERROR_VALIDATION_FAILURE;
    return goPhysicalDevice(h, p->systemId, p->vulkanInstance, out);
}

struct Names {
    const char *list[128];
    char required[4096];

    template<class T> bool merge(T &info, bool device) {
        if (!go_vk::extensions(device, required)) return false;
        uint32_t n = info.enabledExtensionCount;
        if (n > 128 || (n && !info.ppEnabledExtensionNames)) return false;
        for (uint32_t i = 0; i < n; ++i) {
            if (!info.ppEnabledExtensionNames[i]) return false;
            list[i] = info.ppEnabledExtensionNames[i];
        }
        char *next = nullptr;
        for (char *name = strtok_r(required, " ", &next); name; name = strtok_r(nullptr, " ", &next)) {
            bool present = false;
            for (uint32_t i = 0; i < n; ++i) if (!strcmp(name, list[i])) present = true;
            if (present) continue;
            if (n == 128) return false;
            list[n++] = name;
        }
        info.ppEnabledExtensionNames = list;
        info.enabledExtensionCount = n;
        return true;
    }
};

XRAPI_ATTR XrResult XRAPI_CALL goCreateVulkanInstance(XrInstance h, const XrVulkanInstanceCreateInfoKHR *p,
                                                    VkInstance *out, VkResult *result) {
    if (!p || p->type != XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR || !p->vulkanCreateInfo ||
        p->createFlags || !p->pfnGetInstanceProcAddr || !out || !result) return XR_ERROR_VALIDATION_FAILURE;
    XrResult r = checkVK(h, p->systemId);
    if (XR_FAILED(r)) return r;
    auto create = (PFN_vkCreateInstance)p->pfnGetInstanceProcAddr(nullptr, "vkCreateInstance");
    if (go_vk::path == go_vk::Path::Shared &&
        create != (PFN_vkCreateInstance)go_vk::get(nullptr, "vkCreateInstance"))
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    VkInstanceCreateInfo ci = *p->vulkanCreateInfo;
    Names names{};
    if (!create || !names.merge(ci, false)) return XR_ERROR_RUNTIME_FAILURE;
    *result = create(&ci, p->vulkanAllocator, out);
    __android_log_print(ANDROID_LOG_INFO, "PacificXR", "vkCreateInstance result=%d", *result);
    if (*result == VK_SUCCESS) {
        go_vk::get = p->pfnGetInstanceProcAddr;
        go_vk::instance = *out;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL goCreateVulkanDevice(XrInstance h, const XrVulkanDeviceCreateInfoKHR *p,
                                                  VkDevice *out, VkResult *result) {
    if (!p || p->type != XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR || !p->vulkanCreateInfo ||
        p->createFlags || !p->pfnGetInstanceProcAddr || !out || !result) return XR_ERROR_VALIDATION_FAILURE;
    XrResult r = checkVK(h, p->systemId);
    if (XR_FAILED(r)) return r;
    if (!go_vk::physical || go_vk::physical != p->vulkanPhysicalDevice ||
        p->pfnGetInstanceProcAddr != go_vk::get)
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    auto create = (PFN_vkCreateDevice)p->pfnGetInstanceProcAddr(go_vk::instance, "vkCreateDevice");
    VkDeviceCreateInfo ci = *p->vulkanCreateInfo;
    Names names{};
    if (!create || !names.merge(ci, true)) return XR_ERROR_RUNTIME_FAILURE;
    *result = create(p->vulkanPhysicalDevice, &ci, p->vulkanAllocator, out);
    __android_log_print(ANDROID_LOG_INFO, "PacificXR", "vkCreateDevice result=%d", *result);
    return XR_SUCCESS;
}

XrResult lookupVK(XrInstance h, const char *name, PFN_xrVoidFunction *fn) {
    auto inst = asInstance(h);
    if (!inst) return XR_ERROR_HANDLE_INVALID;
#define RETURN_IF(n, f) if (!strcmp(name, "xr" #n "KHR")) { \
    *fn = reinterpret_cast<PFN_xrVoidFunction>(f); return XR_SUCCESS; }
    if (extEnabled(inst, XR_KHR_VULKAN_ENABLE_EXTENSION_NAME)) {
        RETURN_IF(GetVulkanInstanceExtensions, goExtensions<false>)
        RETURN_IF(GetVulkanDeviceExtensions, goExtensions<true>)
        RETURN_IF(GetVulkanGraphicsRequirements, goRequirements)
        RETURN_IF(GetVulkanGraphicsDevice, goPhysicalDevice)
    }
    if (extEnabled(inst, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME)) {
        RETURN_IF(CreateVulkanInstance, goCreateVulkanInstance)
        RETURN_IF(CreateVulkanDevice, goCreateVulkanDevice)
        RETURN_IF(GetVulkanGraphicsRequirements2, goRequirements)
        RETURN_IF(GetVulkanGraphicsDevice2, goPhysicalDevice2)
    }
#undef RETURN_IF
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}

// XR_KHR_vulkan_enable permits queue access during Acquire and Release,
// but WaitSwapchainImage must be callable without queue synchronization.
XRAPI_ATTR XrResult XRAPI_CALL goAcquireSwapchainImage(XrSwapchain h,
        const XrSwapchainImageAcquireInfo *p, uint32_t *index) {
    auto r = AcquireSwapchainImage(h, p, index);
    if (XR_FAILED(r)) return r;
    auto sc = asSwapchain(h);
    if (pacificTransfer(sc->gfx, *index, true)) return r;
    --sc->acquiredCount;
    sc->nextAcquire = *index;
    return XR_ERROR_RUNTIME_FAILURE;
}

XRAPI_ATTR XrResult XRAPI_CALL goReleaseSwapchainImage(XrSwapchain h, const XrSwapchainImageReleaseInfo *p) {
    auto sc = asSwapchain(h);
    if (sc && sc->waitedIndex >= 0 && (!p || p->type == XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO)
        && !pacificTransfer(sc->gfx, sc->waitedIndex, false)) return XR_ERROR_RUNTIME_FAILURE;
    return ReleaseSwapchainImage(h, p);
}
