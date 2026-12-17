#pragma once

#define VK_NO_PROTOTYPES
#define XR_USE_GRAPHICS_API_VULKAN
#include "go_marlin.h"
#include "hx_runtime.h"
#include "VrApi.h"
#include "VrApi_Vulkan.h"

// One instance, app graphics queue and XR thread. A private Vulkan driver
// and the system loader must never operate on one another's handles.
namespace go_vk {
enum class Path { GLES, Native, Shared };
extern Path path;
constexpr uint32_t sharedExtent = 1024;
inline uint32_t maxExtent() { return path == Path::Shared ? sharedExtent : 4096; }
extern PFN_vkGetInstanceProcAddr get;
extern VkInstance instance;
extern VkPhysicalDevice physical;
extern VkQueue queue;

struct Chain {
    GoMarlinImage images[3];
    VkCommandBuffer acquire[3], release[3];
    VkFence done[3][2]; // acquire, release
    uint32_t pending[3];
};
bool select(bool vulkan);
void reset();
bool extensions(bool device, char (&names)[4096]);
bool start(const XrGraphicsBindingVulkanKHR &b, EGLDisplay &display, EGLContext &context);
void stop();
bool setup(Chain &chain, ovrTextureSwapChain *textures, uint32_t w, uint32_t h);
bool transfer(Chain &chain, uint32_t i, bool acquire);
bool ready();
void drain(Chain &chain);
void discard(Chain &chain);
} // namespace go_vk

bool pacificTransfer(HxSwapchainGfx *sc, uint32_t index, bool acquire);
