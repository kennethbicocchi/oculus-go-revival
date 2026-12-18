// Compile with the NDK's Vulkan headers on the host. No GPU required.
#include <assert.h>
#include "layer.c"

static int created, destroyed, began, cleared;
static bool fallback;
static VkRenderPass last;

static VkResult fake_create(VkDevice d, const VkRenderPassCreateInfo *ci,
                            const VkAllocationCallbacks *a, VkRenderPass *p) {
    assert(!d && !a);
    if (ci->pAttachments->loadOp == VK_ATTACHMENT_LOAD_OP_DONT_CARE && fallback)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    *p = (VkRenderPass)(uintptr_t)++created;
    return VK_SUCCESS;
}
static void fake_destroy(VkDevice d, VkRenderPass p, const VkAllocationCallbacks *a) {
    assert(!d && !a && p);
    ++destroyed;
}
static void fake_begin(VkCommandBuffer cmd, const VkRenderPassBeginInfo *bi, VkSubpassContents contents) {
    assert(!cmd);
    if (contents == VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS) assert(bi->renderPass == last);
    last = bi->renderPass;
    ++began;
}
static void fake_clear(VkCommandBuffer cmd, uint32_t count, const VkClearAttachment *a,
                       uint32_t rects, const VkClearRect *r) {
    assert(!cmd && count == 1 && rects == 1);
    assert(a->colorAttachment == 0 && a->aspectMask == VK_IMAGE_ASPECT_COLOR_BIT);
    assert(a->clearValue.color.float32[1] == 0.25f);
    assert(r->rect.offset.x == 7 && r->rect.extent.width == 123);
    assert(r->layerCount == 1 && r->baseArrayLayer == 0);
    ++cleared;
}

int main(void) {
    create_pass = fake_create;
    destroy_pass = fake_destroy;
    begin_pass = fake_begin;
    clear_attachments = fake_clear;
    uint32_t mask = 3;
    VkRenderPassMultiviewCreateInfo mv = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
        .subpassCount=1, .pViewMasks=&mask};
    VkAttachmentDescription color = {.format=VK_FORMAT_R8G8B8A8_UNORM,
        .samples=VK_SAMPLE_COUNT_1_BIT, .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR};
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {.colorAttachmentCount=1, .pColorAttachments=&ref};
    VkRenderPassCreateInfo rp = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .pNext=&mv,
        .subpassCount=1, .pSubpasses=&sub, .attachmentCount=1, .pAttachments=&color};
    assert(eligible(&rp));
    mask = 1;
    assert(!eligible(&rp));
    mask = 3;
    color.samples = VK_SAMPLE_COUNT_4_BIT;
    assert(!eligible(&rp));
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    rp.dependencyCount = 1;
    assert(!eligible(&rp));
    rp.dependencyCount = 0;
    VkRenderPass pass;
    for (int branch = 0; branch < 3; ++branch) {
        affected = branch != 0;
        fallback = branch == 1;
        assert(make_pass(NULL, &rp, NULL, &pass) == VK_SUCCESS);
        assert(color.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
        VkClearValue v = {.color.float32={0, 0.25f, 1, 1}};
        VkRenderPassBeginInfo bi = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass=pass,
            .renderArea={{7,5},{123,99}}, .clearValueCount=1, .pClearValues=&v};
        last = pass;
        begin(NULL, &bi, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);
        assert(last == pass && cleared == 0);
        begin(NULL, &bi, VK_SUBPASS_CONTENTS_INLINE);
        assert(bi.renderPass == pass && (last != pass) == (branch == 2));
        drop_pass(NULL, pass, NULL);
        assert(!passes);
    }
    assert(began == 6 && created == 4 && destroyed == 4 && cleared == 1);
    return 0;
}
