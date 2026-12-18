// Reuse the repository's direct vk0 probe. Open one trusted HAL in one shell process.
#define VK_USE_PLATFORM_ANDROID_KHR 1
#define main original_main
#include "probe.c"
#undef main
static void *load(const char *dir, const char *name);
#include "chain.h"
#include "draw.h"
#include "share.h"

static PFN_vkCreateInstance real_create;
static PFN_vkGetInstanceProcAddr driver_get;
static int core11;

// The repository probe checks the Vulkan 1.0 + KHR path. Check the separate
// core 1.1 dispatch and view limit when an app actually requests 1.1.
static int inspect11(VkInstance instance) {
#define CORE(fn) PFN_##fn fn = (PFN_##fn)driver_get(instance, #fn); if (!fn) return 0
    CORE(vkEnumeratePhysicalDevices);
    CORE(vkGetPhysicalDeviceProperties);
    VkPhysicalDevice gpu;
    uint32_t n = 1;
    if (vkEnumeratePhysicalDevices(instance, &n, &gpu) != VK_SUCCESS || n != 1) return 0;
    VkPhysicalDeviceProperties info;
    vkGetPhysicalDeviceProperties(gpu, &info);
    if (info.apiVersion < VK_API_VERSION_1_1) return 0;
    CORE(vkGetPhysicalDeviceFeatures2);
    CORE(vkGetPhysicalDeviceProperties2);
#undef CORE
    VkPhysicalDeviceMultiviewFeatures mv = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    VkPhysicalDeviceFeatures2 features = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext=&mv};
    vkGetPhysicalDeviceFeatures2(gpu, &features);
    VkPhysicalDeviceMultiviewProperties limits = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES};
    VkPhysicalDeviceProperties2 properties = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext=&limits};
    vkGetPhysicalDeviceProperties2(gpu, &properties);
    printf("core11.multiview=%u maxMultiviewViewCount=%u\n",
           mv.multiview, limits.maxMultiviewViewCount);
    return 1;
}
static VKAPI_ATTR VkResult VKAPI_CALL create11(const VkInstanceCreateInfo *info,
        const VkAllocationCallbacks *callbacks, VkInstance *instance) {
    VkApplicationInfo app = *info->pApplicationInfo;
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo request = *info;
    request.pApplicationInfo = &app;
    VkResult r = real_create(&request, callbacks, instance);
    if (r == VK_SUCCESS) {
        core11 = inspect11(*instance);
        printf("core11.physical_queries=%s\n", core11 ? "available" : "unavailable");
    }
    return r;
}
static void *load(const char *dir, const char *name) {
    char path[1024];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (n < 0 || n >= (int)sizeof(path)) return NULL;
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) fprintf(stderr, "dlopen(%s): %s\n", path, dlerror());
    return h;
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    REQUIRE(getuid() == 2000 && geteuid() == 2000, "Run with unprivileged adb shell (uid 2000)");
    REQUIRE(argc == 3 && argv[1][0] == '/',
        "usage: test /absolute/dir check|v10|v11|draw|clear|explicit|border|pair|rewrite|"
        "share|share-large|layer-clear|layer-border");
    int check = !strcmp(argv[2], "check"), v11 = !strcmp(argv[2], "v11");
    int layer = !strcmp(argv[2], "layer-clear") || !strcmp(argv[2], "layer-border");
    int draw = layer || !strcmp(argv[2], "pair") || !strcmp(argv[2], "draw") ||
               !strcmp(argv[2], "clear") || !strcmp(argv[2], "explicit") ||
               !strcmp(argv[2], "border") || !strcmp(argv[2], "rewrite");
    int large = !strcmp(argv[2], "share-large");
    int share = large || !strcmp(argv[2], "share");
    REQUIRE(check || v11 || draw || share || !strcmp(argv[2], "v10"), "Unknown test mode");
    void *bridge = load(argv[1], "libnativewindow.so");
    REQUIRE(bridge, "Could not load local bridge");
    int (*selftest)(void) = (int (*)(void))dlsym(bridge, "go_buffer_test");
    REQUIRE(selftest, "Wrong native window library");
    if (check) {
        int r = selftest();
        printf("gralloc.rgba8.allocate_ref_release=%d\n", r);
        return r != 0;
    }
    void *h = load(argv[1], "marlin.so");
    REQUIRE(h, "Could not load marlin HAL");
    const Module *m = dlsym(h, "HMI");
    REQUIRE(m && m->tag == 0x48574d54 && m->id && !strcmp(m->id, "vulkan")
            && m->methods && m->methods->open, "Invalid Vulkan HAL module");
    Device *dev = NULL;
    REQUIRE(!m->methods->open(m, "vk0", &dev) && dev && dev->tag == 0x48574454,
            "HAL failed to open vk0");
    Driver *driver = (Driver *)dev;
    REQUIRE(driver->get && driver->create, "Missing instance functions");
    if (draw) return draw_stereo(driver, argv[2], layer ? argv[1] : NULL);
    if (share) return share_ahb(driver, bridge, large);
    PFN_vkEnumerateInstanceVersion version = (PFN_vkEnumerateInstanceVersion)
        driver->get(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
    if (version) {
        uint32_t api = 0;
        VkResult version_result = version(&api);
        if (version_result != VK_SUCCESS) printf("instance.version_query_error=%d\n", version_result);
        else printf("instance.api=%u.%u.%u\n", VK_VERSION_MAJOR(api), VK_VERSION_MINOR(api),
               VK_VERSION_PATCH(api));
    } else {
        puts("instance.enumerate_version=absent");
    }
    real_create = driver->create;
    printf("instance.request=1.%d bits=%zu\n", v11, 8 * sizeof(void *));
    driver_get = driver->get;
    int r = probe(driver->enumerate, v11 ? create11 : real_create, driver_get);
    return r || (v11 && !core11);
}
