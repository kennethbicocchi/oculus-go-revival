// Explicit v1 loader layer for the Go + Marlin test harness.
// Deliberately limited to a single instance and device in the test process.
#include <vulkan/vk_layer.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define PUBLIC __attribute__((visibility("default")))
#define NAME "VK_LAYER_GO_multiview_clear"
#define CAST(f) ((PFN_vkVoidFunction)(f))

static const VkLayerProperties props = {
    NAME, VK_API_VERSION_1_1, 1, "Go Adreno 530 stereo color clear workaround"
};

PUBLIC VkResult vkEnumerateInstanceLayerProperties(uint32_t *n, VkLayerProperties *out) {
    if (out && !*n) return VK_INCOMPLETE;
    if (out) *out = props;
    *n = 1;
    return VK_SUCCESS;
}

PUBLIC VkResult vkEnumerateDeviceLayerProperties(VkPhysicalDevice gpu, uint32_t *n,
                                                VkLayerProperties *out) {
    (void)gpu;
    return vkEnumerateInstanceLayerProperties(n, out);
}

PUBLIC VkResult vkEnumerateInstanceExtensionProperties(const char *name, uint32_t *n,
                                                      VkExtensionProperties *out) {
    (void)out;
    if (!name || strcmp(name, NAME)) return VK_ERROR_LAYER_NOT_PRESENT;
    *n = 0;
    return VK_SUCCESS;
}

typedef struct Pass {
    VkRenderPass original, alternate;
    struct Pass *next;
} Pass;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool have_instance, have_device, affected;
static VkInstance instance;
static PFN_vkGetInstanceProcAddr next_instance;
static PFN_vkGetDeviceProcAddr next_device;
static PFN_vkCreateRenderPass create_pass;
static PFN_vkDestroyRenderPass destroy_pass;
static PFN_vkCmdBeginRenderPass begin_pass;
static PFN_vkCmdClearAttachments clear_attachments;
static Pass *passes;

PUBLIC VkResult vkEnumerateDeviceExtensionProperties(VkPhysicalDevice gpu, const char *name,
                                                     uint32_t *n, VkExtensionProperties *out) {
    if (name) return vkEnumerateInstanceExtensionProperties(name, n, out);
    if (!next_instance) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkEnumerateDeviceExtensionProperties f = (PFN_vkEnumerateDeviceExtensionProperties)
        next_instance(instance, "vkEnumerateDeviceExtensionProperties");
    return f(gpu, name, n, out);
}

static void release_slot(bool *slot) {
    pthread_mutex_lock(&lock);
    *slot = false;
    pthread_mutex_unlock(&lock);
}

static bool reserve_slot(bool *slot) {
    pthread_mutex_lock(&lock);
    bool available = !*slot;
    *slot = true;
    pthread_mutex_unlock(&lock);
    return available;
}

static VKAPI_ATTR VkResult VKAPI_CALL make_instance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a,
                              VkInstance *out) {
    VkLayerInstanceCreateInfo *l = (VkLayerInstanceCreateInfo *)ci->pNext;
    while (l && (l->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO ||
                 l->function != VK_LAYER_LINK_INFO)) l = (VkLayerInstanceCreateInfo *)l->pNext;
    if (!l || !l->u.pLayerInfo || !reserve_slot(&have_instance)) return VK_ERROR_INITIALIZATION_FAILED;
    next_instance = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    l->u.pLayerInfo = l->u.pLayerInfo->pNext;
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)next_instance(NULL, "vkCreateInstance");
    VkResult r = create ? create(ci, a, out) : VK_ERROR_INITIALIZATION_FAILED;
    if (r == VK_SUCCESS) instance = *out;
    else release_slot(&have_instance);
    return r;
}

static VKAPI_ATTR void VKAPI_CALL drop_instance(VkInstance i, const VkAllocationCallbacks *a) {
    ((PFN_vkDestroyInstance)next_instance(i, "vkDestroyInstance"))(i, a);
    next_instance = NULL;
    instance = NULL;
    release_slot(&have_instance);
}

static VKAPI_ATTR VkResult VKAPI_CALL make_device(VkPhysicalDevice gpu, const VkDeviceCreateInfo *ci,
                            const VkAllocationCallbacks *a, VkDevice *out) {
    VkLayerDeviceCreateInfo *l = (VkLayerDeviceCreateInfo *)ci->pNext;
    while (l && (l->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO ||
                 l->function != VK_LAYER_LINK_INFO)) l = (VkLayerDeviceCreateInfo *)l->pNext;
    if (!l || !l->u.pLayerInfo || !reserve_slot(&have_device)) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr get = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    next_device = l->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    l->u.pLayerInfo = l->u.pLayerInfo->pNext;
    PFN_vkCreateDevice create = (PFN_vkCreateDevice)get(instance, "vkCreateDevice");
    VkResult r = create ? create(gpu, ci, a, out) : VK_ERROR_INITIALIZATION_FAILED;
    if (r != VK_SUCCESS) {
        release_slot(&have_device);
        return r;
    }
    VkPhysicalDeviceProperties p;
    ((PFN_vkGetPhysicalDeviceProperties)next_instance(instance, "vkGetPhysicalDeviceProperties"))(gpu, &p);
    affected = p.vendorID == 0x5143 && p.deviceID == 0x5030004 &&
               p.apiVersion == VK_MAKE_VERSION(1, 1, 87) && p.driverVersion == 0x80180000;
    create_pass = (PFN_vkCreateRenderPass)next_device(*out, "vkCreateRenderPass");
    destroy_pass = (PFN_vkDestroyRenderPass)next_device(*out, "vkDestroyRenderPass");
    begin_pass = (PFN_vkCmdBeginRenderPass)next_device(*out, "vkCmdBeginRenderPass");
    clear_attachments = (PFN_vkCmdClearAttachments)next_device(*out, "vkCmdClearAttachments");
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL drop_device(VkDevice d, const VkAllocationCallbacks *a) {
    // Vulkan requires all render passes to be destroyed before their device.
    ((PFN_vkDestroyDevice)next_device(d, "vkDestroyDevice"))(d, a);
    next_device = NULL;
    release_slot(&have_device);
}

static bool eligible(const VkRenderPassCreateInfo *ci) {
    if (ci->flags || ci->attachmentCount != 1 || ci->subpassCount != 1 || ci->dependencyCount)
        return false;
    const VkRenderPassMultiviewCreateInfo *mv = ci->pNext;
    if (!mv || mv->sType != VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO || mv->pNext ||
        mv->subpassCount != 1 || mv->pViewMasks[0] != 3) return false;
    const VkAttachmentDescription *color = ci->pAttachments;
    const VkSubpassDescription *sub = ci->pSubpasses;
    return !color->flags && color->format == VK_FORMAT_R8G8B8A8_UNORM &&
        color->samples == VK_SAMPLE_COUNT_1_BIT && color->loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR &&
        color->storeOp == VK_ATTACHMENT_STORE_OP_STORE && !sub->flags &&
        sub->pipelineBindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS && !sub->inputAttachmentCount &&
        !sub->pResolveAttachments && !sub->pDepthStencilAttachment && !sub->preserveAttachmentCount &&
        sub->colorAttachmentCount == 1 && sub->pColorAttachments->attachment == 0 &&
        sub->pColorAttachments->layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
}

// Keep the application handle intact. Attachment load operations do not
// affect compatibility, so the same pipeline and framebuffer work on both.
static VKAPI_ATTR VkResult VKAPI_CALL make_pass(VkDevice d, const VkRenderPassCreateInfo *ci,
                          const VkAllocationCallbacks *a, VkRenderPass *out) {
    VkResult r = create_pass(d, ci, a, out);
    if (r != VK_SUCCESS || !affected || !eligible(ci)) return r;
    Pass *rec = malloc(sizeof(*rec));
    if (!rec) return r;
    rec->original = *out;
    VkAttachmentDescription color = *ci->pAttachments;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkRenderPassCreateInfo alt = *ci;
    alt.pAttachments = &color;
    if (create_pass(d, &alt, a, &rec->alternate) != VK_SUCCESS) {
        free(rec);
        return r;
    }
    pthread_mutex_lock(&lock);
    rec->next = passes;
    passes = rec;
    pthread_mutex_unlock(&lock);
    return r;
}

static VKAPI_ATTR void VKAPI_CALL drop_pass(VkDevice d, VkRenderPass p, const VkAllocationCallbacks *a) {
    pthread_mutex_lock(&lock);
    Pass **at = &passes;
    while (*at && (*at)->original != p) at = &(*at)->next;
    Pass *rec = *at;
    if (rec) *at = rec->next;
    pthread_mutex_unlock(&lock);
    if (rec) {
        destroy_pass(d, rec->alternate, a);
        free(rec);
    }
    destroy_pass(d, p, a);
}

static VKAPI_ATTR void VKAPI_CALL begin(VkCommandBuffer cb, const VkRenderPassBeginInfo *start, VkSubpassContents contents) {
    VkRenderPass replacement = VK_NULL_HANDLE;
    if (contents == VK_SUBPASS_CONTENTS_INLINE && !start->pNext && start->clearValueCount) {
        pthread_mutex_lock(&lock);
        for (Pass *it = passes; it; it = it->next)
            if (it->original == start->renderPass) { replacement = it->alternate; break; }
        pthread_mutex_unlock(&lock);
    }
    if (!replacement) {
        begin_pass(cb, start, contents);
        return;
    }
    VkRenderPassBeginInfo alt = *start;
    alt.renderPass = replacement;
    begin_pass(cb, &alt, contents);
    VkClearAttachment color = {.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,
                               .clearValue=start->pClearValues[0]};
    VkClearRect rect = {.rect=start->renderArea, .layerCount=1};
    clear_attachments(cb, 1, &color, 1, &rect);
}

#define MATCH(command, fn) if (!strcmp(name, #command)) return CAST(fn)
static PFN_vkVoidFunction hook(const char *name) {
    MATCH(vkGetDeviceProcAddr, vkGetDeviceProcAddr);
    MATCH(vkDestroyDevice, drop_device);
    MATCH(vkCreateRenderPass, make_pass);
    MATCH(vkDestroyRenderPass, drop_pass);
    MATCH(vkCmdBeginRenderPass, begin);
    return NULL;
}

PUBLIC PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char *name) {
    PFN_vkVoidFunction fn = hook(name);
    return fn ? fn : next_device ? next_device(device, name) : NULL;
}

PUBLIC PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance i, const char *name) {
    MATCH(vkGetInstanceProcAddr, vkGetInstanceProcAddr);
    MATCH(vkCreateInstance, make_instance);
    MATCH(vkEnumerateInstanceLayerProperties, vkEnumerateInstanceLayerProperties);
    MATCH(vkEnumerateInstanceExtensionProperties, vkEnumerateInstanceExtensionProperties);
    if (!i) return NULL;
    MATCH(vkCreateDevice, make_device);
    MATCH(vkDestroyInstance, drop_instance);
    MATCH(vkEnumerateDeviceExtensionProperties, vkEnumerateDeviceExtensionProperties);
    PFN_vkVoidFunction fn = hook(name);
    return fn ? fn : next_instance(i, name);
}
