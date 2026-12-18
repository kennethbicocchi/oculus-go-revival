// Direct Vulkan 1.1 offscreen benchmark. No swapchain or system loader.
// On any unexpected result the disposable process terminates via CHECK/REQUIRE.
#include <time.h>
#include "shaders.h"
#include "view_index.h"
#include "pixels.h"

static uint32_t draw_memory(const VkPhysicalDeviceMemoryProperties *m, uint32_t allowed,
                            VkMemoryPropertyFlags flags) {
    for (uint32_t i = 0; i < m->memoryTypeCount; ++i) {
        if ((allowed & (1u << i)) && (m->memoryTypes[i].propertyFlags & flags) == flags) return i;
    }
    return UINT32_MAX;
}

static int draw_stereo(Driver *driver, const char *mode, const char *layer_dir) {
    const int rewrite = !strcmp(mode, "rewrite");
    const int pair = !strcmp(mode, "pair") || rewrite;
    const int border = !strcmp(mode, "border") || !strcmp(mode, "layer-border");
    const int explicit_clear = !layer_dir && (!strcmp(mode, "explicit") || border);
    const int load_clear = layer_dir || !strcmp(mode, "clear") || pair;
    const unsigned passes = pair ? EYES : 1;
    const unsigned variants = rewrite ? EYES : 1;
    printf("draw.mode=%s\n", mode);
    VkApplicationInfo app = {.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName="go-stereo", .apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo=&app};
    VkInstance instance;
    if (layer_dir) {
        if (open_layer(driver, layer_dir, &ci, &instance)) return 1;
    } else {
        CHECK(driver->create(&ci, NULL, &instance));
    }
    PFN_vkGetInstanceProcAddr get = layer_dir ? layer_gipa : driver->get;
    LOAD(vkDestroyInstance);
    LOAD(vkEnumeratePhysicalDevices);
    LOAD(vkGetPhysicalDeviceProperties2);
    LOAD(vkGetPhysicalDeviceFeatures2);
    LOAD(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD(vkGetPhysicalDeviceMemoryProperties);
    LOAD(vkCreateDevice);
    PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr = layer_dir ? layer_gdpa :
        (PFN_vkGetDeviceProcAddr)get(instance, "vkGetDeviceProcAddr");
    REQUIRE(vkGetDeviceProcAddr, "Missing vkGetDeviceProcAddr");
    VkPhysicalDevice gpu;
    uint32_t n = 1;
    CHECK(vkEnumeratePhysicalDevices(instance, &n, &gpu));
    REQUIRE(n == 1, "Expected one GPU");
    VkPhysicalDeviceMultiviewProperties limits = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES};
    VkPhysicalDeviceProperties2 props = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext=&limits};
    vkGetPhysicalDeviceProperties2(gpu, &props);
    VkPhysicalDeviceMultiviewFeatures mv = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    VkPhysicalDeviceFeatures2 ft = {.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext=&mv};
    vkGetPhysicalDeviceFeatures2(gpu, &ft);
    printf("draw.gpu=%s bits=%zu multiview=%u maxViews=%u\n", props.properties.deviceName,
           sizeof(void *) * 8, mv.multiview, limits.maxMultiviewViewCount);
    REQUIRE(props.properties.apiVersion >= VK_API_VERSION_1_1, "Need Vulkan 1.1");
    REQUIRE(pair || (mv.multiview && limits.maxMultiviewViewCount >= EYES), "Need two views");
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    VkQueueFamilyProperties families[32];
    n = 32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, families);
    uint32_t family = 0;
    while (family < n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) family++;
    REQUIRE(family < n, "Missing graphics queue");
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qi = {.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family, .queueCount=1, .pQueuePriorities=&priority};
    VkPhysicalDeviceMultiviewFeatures enable = {
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .multiview=VK_TRUE};
    VkDeviceCreateInfo dc = {.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext=pair ? NULL : &enable, .queueCreateInfoCount=1, .pQueueCreateInfos=&qi};
    VkDevice dev;
    if (layer_dir) {
        if (open_layer_device(vkCreateDevice, gpu, &dc, &dev)) return 1;
    } else {
        CHECK(vkCreateDevice(gpu, &dc, NULL, &dev));
    }

#define DEVICE_FN(fn) PFN_##fn fn = (PFN_##fn)vkGetDeviceProcAddr(dev, #fn); REQUIRE(fn, "Missing " #fn)
    DEVICE_FN(vkDestroyDevice);
    DEVICE_FN(vkGetDeviceQueue);
    DEVICE_FN(vkCreateImage);
    DEVICE_FN(vkDestroyImage);
    DEVICE_FN(vkGetImageMemoryRequirements);
    DEVICE_FN(vkAllocateMemory);
    DEVICE_FN(vkFreeMemory);
    DEVICE_FN(vkBindImageMemory);
    DEVICE_FN(vkCreateImageView);
    DEVICE_FN(vkDestroyImageView);
    DEVICE_FN(vkCreateBuffer);
    DEVICE_FN(vkDestroyBuffer);
    DEVICE_FN(vkGetBufferMemoryRequirements);
    DEVICE_FN(vkBindBufferMemory);
    DEVICE_FN(vkMapMemory);
    DEVICE_FN(vkUnmapMemory);
    DEVICE_FN(vkInvalidateMappedMemoryRanges);
    DEVICE_FN(vkCreateRenderPass);
    DEVICE_FN(vkDestroyRenderPass);
    DEVICE_FN(vkCreateFramebuffer);
    DEVICE_FN(vkDestroyFramebuffer);
    DEVICE_FN(vkCreateShaderModule);
    DEVICE_FN(vkDestroyShaderModule);
    DEVICE_FN(vkCreatePipelineLayout);
    DEVICE_FN(vkDestroyPipelineLayout);
    DEVICE_FN(vkCreateGraphicsPipelines);
    DEVICE_FN(vkDestroyPipeline);
    DEVICE_FN(vkCreateCommandPool);
    DEVICE_FN(vkDestroyCommandPool);
    DEVICE_FN(vkAllocateCommandBuffers);
    DEVICE_FN(vkBeginCommandBuffer);
    DEVICE_FN(vkEndCommandBuffer);
    DEVICE_FN(vkCmdBeginRenderPass);
    DEVICE_FN(vkCmdEndRenderPass);
    DEVICE_FN(vkCmdBindPipeline);
    DEVICE_FN(vkCmdDraw);
    DEVICE_FN(vkCmdClearAttachments);
    DEVICE_FN(vkCmdPipelineBarrier);
    DEVICE_FN(vkCmdCopyImageToBuffer);
    DEVICE_FN(vkQueueSubmit);
    DEVICE_FN(vkQueueWaitIdle);
#undef DEVICE_FN
    VkQueue queue;
    vkGetDeviceQueue(dev, family, 0, &queue);
    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    const VkExtent3D extent = {SIDE, SIDE, 1};
    const VkImageSubresourceRange layers = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, EYES};
    VkImageCreateInfo ii = {.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType=VK_IMAGE_TYPE_2D, .format=format, .extent=extent, .mipLevels=1, .arrayLayers=EYES,
        .samples=VK_SAMPLE_COUNT_1_BIT, .tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkImage image;
    CHECK(vkCreateImage(dev, &ii, NULL, &image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev, image, &req);
    VkMemoryAllocateInfo alloc = {.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size, .memoryTypeIndex=draw_memory(&memory, req.memoryTypeBits,
                                                              VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    REQUIRE(alloc.memoryTypeIndex != UINT32_MAX, "No device-local image memory");
    VkDeviceMemory local, host;
    CHECK(vkAllocateMemory(dev, &alloc, NULL, &local));
    CHECK(vkBindImageMemory(dev, image, local, 0));
    VkImageViewCreateInfo vi = {.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image=image,
        .viewType=VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format=format, .subresourceRange=layers};
    VkImageView view[EYES];
    for (unsigned i = 0; i < passes; i++) {
        if (pair) {
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.subresourceRange.baseArrayLayer = i;
            vi.subresourceRange.layerCount = 1;
        }
        CHECK(vkCreateImageView(dev, &vi, NULL, &view[i]));
    }

    VkBufferCreateInfo bi = {.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=SIDE*SIDE*EYES*4, .usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buffer;
    CHECK(vkCreateBuffer(dev, &bi, NULL, &buffer));
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = draw_memory(&memory, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    REQUIRE(alloc.memoryTypeIndex != UINT32_MAX, "No host-visible readback memory");
    CHECK(vkAllocateMemory(dev, &alloc, NULL, &host));
    CHECK(vkBindBufferMemory(dev, buffer, host, 0));

    uint32_t mask = 3;
    VkRenderPassMultiviewCreateInfo multi = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
        .subpassCount=1, .pViewMasks=&mask, .correlationMaskCount=1, .pCorrelationMasks=&mask};
    VkAttachmentDescription color = {.format=format, .samples=VK_SAMPLE_COUNT_1_BIT,
        .loadOp=load_clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp=VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount=1, .pColorAttachments=&reference};
    VkRenderPassCreateInfo rp = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .pNext=pair ? NULL : &multi, .attachmentCount=1, .pAttachments=&color, .subpassCount=1, .pSubpasses=&sub};
    VkRenderPass pass;
    CHECK(vkCreateRenderPass(dev, &rp, NULL, &pass));
    VkFramebufferCreateInfo fb = {.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass=pass, .attachmentCount=1, .width=SIDE, .height=SIDE, .layers=1};
    VkFramebuffer target[EYES];
    for (unsigned i = 0; i < passes; i++) {
        fb.pAttachments = &view[i];
        CHECK(vkCreateFramebuffer(dev, &fb, NULL, &target[i]));
    }

    VkShaderModuleCreateInfo sm = {.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=pair ? sizeof(pair_spv) : sizeof(vert_spv), .pCode=pair ? pair_spv : vert_spv};
    VkShaderModule vs[EYES], fs;
    for (unsigned i = 0; i < variants; i++) {
        uint32_t mono[sizeof(vert_spv) / sizeof(uint32_t)];
        if (rewrite) {
            size_t words = sizeof(mono) / sizeof(uint32_t);
            REQUIRE(!go_view_index(vert_spv, words, i, mono, &words),
                    "Unsupported ViewIndex pattern");
            sm.pCode = mono;
            sm.codeSize = words * sizeof(uint32_t);
            printf("draw.specialized_eye=%u bytes=%zu\n", i, sm.codeSize);
        }
        CHECK(vkCreateShaderModule(dev, &sm, NULL, &vs[i]));
    }
    sm.codeSize = sizeof(frag_spv);
    sm.pCode = frag_spv;
    CHECK(vkCreateShaderModule(dev, &sm, NULL, &fs));
    VkPipelineShaderStageCreateInfo stages[] = {
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=vs[0], .pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=fs, .pName="main"}};
    VkPipelineLayoutCreateInfo li = {.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(dev, &li, NULL, &layout));
    VkPipelineVertexInputStateCreateInfo vin = {.sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, SIDE, SIDE, 0, 1};
    VkRect2D bounds = {{0, 0}, {SIDE, SIDE}};
    VkRect2D scissor = {{INSET, INSET}, {SIDE - 2*INSET, SIDE - 2*INSET}};
    VkPipelineViewportStateCreateInfo vp = {.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount=1, .pViewports=&viewport, .scissorCount=1, .pScissors=border ? &scissor : &bounds};
    VkPipelineRasterizationStateCreateInfo raster = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode=VK_POLYGON_MODE_FILL, .cullMode=VK_CULL_MODE_NONE, .lineWidth=1};
    VkPipelineMultisampleStateCreateInfo samples = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState rgba = {.colorWriteMask=15};
    VkPipelineColorBlendStateCreateInfo blend = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount=1, .pAttachments=&rgba};
    VkGraphicsPipelineCreateInfo pi = {.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount=2, .pStages=stages, .pVertexInputState=&vin, .pInputAssemblyState=&assembly,
        .pViewportState=&vp, .pRasterizationState=&raster, .pMultisampleState=&samples,
        .pColorBlendState=&blend, .layout=layout, .renderPass=pass};
    VkPipeline pipeline[EYES];
    puts("draw.pipeline=compiling");
    for (unsigned i = 0; i < variants; i++) {
        stages[0].module = vs[i];
        CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pi, NULL, &pipeline[i]));
    }

    VkCommandPoolCreateInfo pool_info = {.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex=family};
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(dev, &pool_info, NULL, &pool));
    VkCommandBufferAllocateInfo cb = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool, .level=VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount=2};
    VkCommandBuffer commands[2];
    CHECK(vkAllocateCommandBuffers(dev, &cb, commands));
    VkCommandBuffer render = commands[0], copy = commands[1];
    VkCommandBufferBeginInfo begin = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vkBeginCommandBuffer(render, &begin));
    VkClearValue clear = {.color.float32={0, 0, 0, 1}};
    if (border) clear.color.float32[0] = clear.color.float32[2] = 1.0f;
    VkRenderPassBeginInfo start = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass=pass, .renderArea=bounds, .clearValueCount=1,
        .pClearValues=&clear};
    for (unsigned i = 0; i < passes; i++) {
        start.framebuffer = target[i];
        vkCmdBeginRenderPass(render, &start, VK_SUBPASS_CONTENTS_INLINE);
        // Multiview clears use layerCount 1. The subpass view mask
        // distributes the operation across the active layers.
        if (explicit_clear) {
            VkClearAttachment fill = {.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,
                .clearValue.color.float32={1, 0, 1, 1}};
            VkClearRect rect = {.rect=bounds, .layerCount=1};
            vkCmdClearAttachments(render, 1, &fill, 1, &rect);
        }
        vkCmdBindPipeline(render, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline[rewrite ? i : 0]);
        // Only pair selects its eye via firstInstance. Rewrite specializes
        // the source SPIR-V per eye and uses the original drawing arguments.
        vkCmdDraw(render, 3, 1, 0, rewrite ? 0 : i);
        vkCmdEndRenderPass(render);
    }
    CHECK(vkEndCommandBuffer(render));

    CHECK(vkBeginCommandBuffer(copy, &begin));
    VkImageMemoryBarrier read = {.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .image=image, .subresourceRange=layers};
    vkCmdPipelineBarrier(copy, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, NULL, 0, NULL, 1, &read);
    VkBufferImageCopy region = {.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, EYES},
        .imageExtent=extent};
    vkCmdCopyImageToBuffer(copy, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    VkBufferMemoryBarrier to_host = {.sType=VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask=VK_ACCESS_HOST_READ_BIT,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .buffer=buffer, .size=VK_WHOLE_SIZE};
    vkCmdPipelineBarrier(copy, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 0, NULL, 1, &to_host, 0, NULL);
    CHECK(vkEndCommandBuffer(copy));

    printf("draw.extent=%ux%u layers=%u warmup=%u samples=%u\n", SIDE, SIDE, EYES, WARMUP, SAMPLES);
    VkSubmitInfo submit = {.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount=1,
        .pCommandBuffers=&render};
    double ms[SAMPLES];
    for (int i = -WARMUP; i < SAMPLES; i++) {
        struct timespec a, b;
        REQUIRE(clock_gettime(CLOCK_MONOTONIC, &a) == 0, "Read monotonic clock");
        CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        CHECK(vkQueueWaitIdle(queue));
        REQUIRE(clock_gettime(CLOCK_MONOTONIC, &b) == 0, "Read monotonic clock");
        if (i >= 0) {
            ms[i] = (b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1.e6;
            REQUIRE(ms[i] > 0, "Invalid wall interval");
        }
    }

    submit.pCommandBuffers = &copy;
    CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
    void *mapped = NULL;
    CHECK(vkMapMemory(dev, host, 0, VK_WHOLE_SIZE, 0, &mapped));
    VkMappedMemoryRange range = {.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory=host, .size=VK_WHOLE_SIZE};
    CHECK(vkInvalidateMappedMemoryRanges(dev, 1, &range));
    unsigned failures = 0;
    for (unsigned eye = 0; eye < EYES; eye++) {
        uint32_t hash;
        unsigned bad = verify_eye((uint8_t *)mapped + eye * SIDE * SIDE * 4, eye, border, &hash);
        printf("eye.%u fnv1a=%08x mismatches=%u\n", eye, hash, bad);
        failures += bad;
    }
    vkUnmapMemory(dev, host);
    vkDestroyCommandPool(dev, pool, NULL);
    for (unsigned i = 0; i < variants; i++) vkDestroyPipeline(dev, pipeline[i], NULL);
    vkDestroyPipelineLayout(dev, layout, NULL);
    for (unsigned i = 0; i < variants; i++) vkDestroyShaderModule(dev, vs[i], NULL);
    vkDestroyShaderModule(dev, fs, NULL);
    for (unsigned i = 0; i < passes; i++) vkDestroyFramebuffer(dev, target[i], NULL);
    vkDestroyRenderPass(dev, pass, NULL);
    vkDestroyBuffer(dev, buffer, NULL);
    for (unsigned i = 0; i < passes; i++) vkDestroyImageView(dev, view[i], NULL);
    vkDestroyImage(dev, image, NULL);
    vkFreeMemory(dev, host, NULL);
    vkFreeMemory(dev, local, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
    REQUIRE(!failures, "Stereo pixel verification failed");
    print_times(ms);
    return 0;
}
