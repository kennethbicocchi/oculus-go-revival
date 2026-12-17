#pragma once
#include <vulkan/vulkan.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GoMarlinImage {
    VkImage image;
    VkDeviceMemory memory;
    EGLImageKHR egl;
    void *storage;
} GoMarlinImage;

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL go_marlin_get(VkInstance instance, const char *name);
// Zero means success. Import an exclusive external RGBA8 VkImage, with a
// matching EGL image for use on the stock Go GL driver on the same device.
int go_marlin_image(VkInstance instance, VkDevice device, EGLDisplay display,
                    uint32_t width, uint32_t height, VkImageUsageFlags usage, GoMarlinImage *out);
// Caller must release all Vulkan views, GL textures and compositor work first.
void go_marlin_destroy(VkInstance instance, VkDevice device, EGLDisplay display, GoMarlinImage *image);

#ifdef __cplusplus
}
#endif
