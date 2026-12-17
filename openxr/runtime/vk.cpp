#include "vk.h"

#include <android/log.h>
#include <dlfcn.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <string.h>

#define INFO(...) __android_log_print(ANDROID_LOG_INFO, "PacificXR", __VA_ARGS__)
#define ERR(...) __android_log_print(ANDROID_LOG_ERROR, "PacificXR", __VA_ARGS__)
#define VK_CHECK(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
        ERR("%s result=%d", #call, r_); return false; } } while (0)

namespace go_vk {
Path path;
PFN_vkGetInstanceProcAddr get;
VkInstance instance;
VkPhysicalDevice physical;
VkQueue queue;

namespace {
void *lib;
decltype(&go_marlin_image) importImage;
decltype(&go_marlin_destroy) destroyImage;
PFNGLEGLIMAGETARGETTEXTURE2DOESPROC bindImage;
EGLDisplay display;
EGLSurface surface;
EGLContext context;
VkDevice device;
uint32_t family;
VkCommandPool pool;
bool created;
PFN_vkQueueSubmit submit;
PFN_vkQueueWaitIdle idle;
PFN_vkCreateFence createFence;
PFN_vkDestroyFence destroyFence;
PFN_vkWaitForFences waitFences;
PFN_vkResetFences resetFences;
PFN_vkDestroyCommandPool destroyPool;
PFN_vkAllocateCommandBuffers allocate;
PFN_vkFreeCommandBuffers freeBuffers;
PFN_vkBeginCommandBuffer begin;
PFN_vkCmdPipelineBarrier barrier;
PFN_vkEndCommandBuffer end;

// The application owns no EGL state in a Vulkan session. Use an offscreen
// context only to give the VrApi GLES compositor a view of the same storage.
bool createEGL() {
    if (eglGetCurrentContext() != EGL_NO_CONTEXT) return false;
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!display || !eglInitialize(display, nullptr, nullptr)) return false;
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_RED_SIZE,8, EGL_GREEN_SIZE,8,
        EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_SAMPLES,0, EGL_NONE};
    const EGLint es[] = {EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    const EGLint pb[] = {EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
    EGLConfig config;
    EGLint n;
    if (!eglChooseConfig(display, attrs, &config, 1, &n) || n != 1) return false;
    context = eglCreateContext(display, config, nullptr, es);
    surface = eglCreatePbufferSurface(display, config, pb);
    bindImage = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    return context && surface && bindImage && eglMakeCurrent(display, surface, surface, context);
}
} // namespace

bool select(bool vulkan) {
    if (!vulkan) return true;
    // Only use the private driver if the app explicitly loaded it. A
    // private handle cannot be passed to the system's Vulkan dispatch.
    lib = dlopen("libgo_vk.so", RTLD_NOLOAD | RTLD_NOW);
    if (lib) {
        path = Path::Shared;
        get = (PFN_vkGetInstanceProcAddr)dlsym(lib, "go_marlin_get");
        importImage = (decltype(importImage))dlsym(lib, "go_marlin_image");
        destroyImage = (decltype(destroyImage))dlsym(lib, "go_marlin_destroy");
        INFO("Vulkan binding: client Marlin + shared EGL images");
        return get && importImage && destroyImage;
    }
    path = Path::Native;
    lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (lib) get = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    INFO("Vulkan binding: native VrApi + system Vulkan");
    return get != nullptr;
}

void reset() {
    if (lib) dlclose(lib);
    lib = nullptr;
    get = nullptr;
    instance = nullptr;
    physical = nullptr;
    path = Path::GLES;
}

bool extensions(bool forDevice, char (&names)[4096]) {
    if (path == Path::Shared) {
        // The separate Marlin client shim requests 1.1, including for
        // the sample's API 1.0 request. Other dependencies are core there.
        strcpy(names, forDevice ?
            "VK_ANDROID_external_memory_android_hardware_buffer VK_EXT_queue_family_foreign" : "");
    } else {
        uint32_t size = sizeof(names);
        ovrResult r = forDevice ? vrapi_GetDeviceExtensionsVulkan(names, &size)
                               : vrapi_GetInstanceExtensionsVulkan(names, &size);
        if (r != 0 || size > sizeof(names)) {
            ERR("VrApi Vulkan extension query failed %d size=%u", r, size);
            return false;
        }
        names[sizeof(names)-1] = 0;
    }
    INFO("%s extensions: %s", forDevice ? "Device" : "Instance", names);
    return true;
}

bool start(const XrGraphicsBindingVulkanKHR &b, EGLDisplay &d, EGLContext &c) {
    if (!b.device || !b.physicalDevice || b.instance != instance || b.physicalDevice != physical)
        return false;
    device = b.device;
    family = b.queueFamilyIndex;
    auto gd = (PFN_vkGetDeviceProcAddr)get(instance, "vkGetDeviceProcAddr");
    if (!gd) return false;
#define LOAD(var, name) auto var = (PFN_##name)gd(device, #name); if (!var) return false
    LOAD(getQueue, vkGetDeviceQueue);
    LOAD(createPool, vkCreateCommandPool);
#undef LOAD
#define LOAD(var, name) var = (PFN_##name)gd(device, #name); if (!var) return false
    LOAD(submit, vkQueueSubmit);
    LOAD(idle, vkQueueWaitIdle);
    LOAD(createFence, vkCreateFence);
    LOAD(destroyFence, vkDestroyFence);
    LOAD(waitFences, vkWaitForFences);
    LOAD(resetFences, vkResetFences);
    LOAD(destroyPool, vkDestroyCommandPool);
    LOAD(allocate, vkAllocateCommandBuffers);
    LOAD(freeBuffers, vkFreeCommandBuffers);
    LOAD(begin, vkBeginCommandBuffer);
    LOAD(barrier, vkCmdPipelineBarrier);
    LOAD(end, vkEndCommandBuffer);
#undef LOAD
    auto families = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)
        get(instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    if (!families) return false;
    VkQueueFamilyProperties props[16];
    uint32_t count = 16;
    families(physical, &count, props);
    if (family >= count || b.queueIndex >= props[family].queueCount ||
        !(props[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) return false;
    getQueue(device, family, b.queueIndex, &queue);
    if (!queue) return false;
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    ci.queueFamilyIndex = family;
    VkCommandPool result = VK_NULL_HANDLE;
    VK_CHECK(createPool(device, &ci, nullptr, &result));
    pool = result;
    if (path == Path::Shared) {
        if (!createEGL()) { ERR("Cannot open EGL context %#x", eglGetError()); return false; }
        d = display;
        c = context;
    } else {
        ovrSystemCreateInfoVulkan v{instance, physical, device};
        ovrResult r = vrapi_CreateSystemVulkan(&v);
        INFO("VrApi CreateSystemVulkan result=%d", r);
        if (r != 0) return false;
        created = true;
    }
    return true;
}

void stop() {
    if (created) vrapi_DestroySystemVulkan();
    created = false;
    if (pool) destroyPool(device, pool, nullptr);
    pool = VK_NULL_HANDLE;
    queue = nullptr;
    device = nullptr;
    if (display) {
        eglMakeCurrent(display, nullptr, nullptr, nullptr);
        if (surface) eglDestroySurface(display, surface);
        if (context) eglDestroyContext(display, context);
        eglTerminate(display);
        display = nullptr;
        surface = nullptr;
        context = nullptr;
    }
}

static bool record(VkCommandBuffer cmd, VkImage image, bool acquire) {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK_CHECK(begin(cmd, &bi));
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    const bool shared = path == Path::Shared;
    if (shared) {
        b.srcQueueFamilyIndex = acquire ? VK_QUEUE_FAMILY_FOREIGN_EXT : family;
        b.dstQueueFamilyIndex = acquire ? family : VK_QUEUE_FAMILY_FOREIGN_EXT;
    }
    b.oldLayout = acquire ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.newLayout = acquire ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL :
        shared ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.srcAccessMask = acquire ? 0 : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    b.dstAccessMask = acquire ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT :
        shared ? 0 : VK_ACCESS_SHADER_READ_BIT;
    barrier(cmd, acquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            acquire ? VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT :
                shared ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &b);
    VK_CHECK(end(cmd));
    return true;
}

bool setup(Chain &chain, ovrTextureSwapChain *textures, uint32_t w, uint32_t h) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 3;
    VK_CHECK(allocate(device, &ai, chain.acquire));
    VK_CHECK(allocate(device, &ai, chain.release));
    for (int i = 0; i < 3; ++i) {
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (VkFence &fence : chain.done[i]) {
            VkFence f = VK_NULL_HANDLE;
            VK_CHECK(createFence(device, &fci, nullptr, &f));
            fence = f;
        }
        auto &item = chain.images[i];
        if (path == Path::Native) {
            item.image = vrapi_GetTextureSwapChainBufferVulkan(textures, i);
        } else {
            int r = importImage(instance, device, display, w, h,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &item);
            if (r != 0) { ERR("Shared image import failed %d", r); return false; }
            GLuint name = vrapi_GetTextureSwapChainHandle(textures, i);
            glBindTexture(GL_TEXTURE_2D, name);
            GLint immutable = 0;
            glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
            bindImage(GL_TEXTURE_2D, item.egl);
            GLenum error = glGetError();
            INFO("Marlin bound VrApi texture=%u immutable=%d GL=%#x", name, immutable, error);
            if (!name || error) {
                glBindTexture(GL_TEXTURE_2D, 0);
                return false;
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
            if (glGetError() != GL_NO_ERROR) return false;
        }
        if (!item.image || !record(chain.acquire[i], item.image, true) ||
            !record(chain.release[i], item.image, false)) return false;
    }
    INFO("Vulkan swapchain %ux%u x3 %s", w, h, path==Path::Shared ? "shared" : "native");
    return true;
}

bool transfer(Chain &chain, uint32_t i, bool acquire) {
    if (i >= 3) return false;
    auto &count = chain.pending[i];
    auto &fences = chain.done[i];
    // Track both submits so even a swapchain abandoned between acquire
    // and release can be destroyed without touching the client's queue.
    if (acquire && count) {
        VK_CHECK(waitFences(device, count, fences, VK_TRUE, UINT64_MAX));
        VK_CHECK(resetFences(device, count, fences));
        count = 0;
    }
    if (count != (acquire ? 0u : 1u)) return false;
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    s.commandBufferCount = 1;
    s.pCommandBuffers = acquire ? &chain.acquire[i] : &chain.release[i];
    VK_CHECK(submit(queue, 1, &s, fences[count]));
    ++count;
    return true;
}

bool ready() {
    // Native VrApi inserts a fence in the supplied queue. In shared mode
    // wait for both releases before the compositor samples EGL images.
    if (path == Path::Shared) VK_CHECK(idle(queue));
    return true;
}

void drain(Chain &chain) {
    for (uint32_t i = 0; i < 3; ++i) {
        if (chain.pending[i] &&
            waitFences(device, chain.pending[i], chain.done[i], VK_TRUE, UINT64_MAX) != VK_SUCCESS)
            ERR("Failed to drain Vulkan swapchain image %u", i);
    }
}

void discard(Chain &chain) {
    for (auto &pair : chain.done)
        for (auto &f : pair)
            if (f) destroyFence(device, f, nullptr);
    if (chain.acquire[0]) freeBuffers(device, pool, 3, chain.acquire);
    if (chain.release[0]) freeBuffers(device, pool, 3, chain.release);
    if (path == Path::Shared)
        for (auto &item : chain.images)
            if (item.storage) destroyImage(instance, device, display, &item);
}
} // namespace go_vk
