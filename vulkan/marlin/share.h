// Include after probe.c with VK_USE_PLATFORM_ANDROID_KHR enabled.
// Share one process-local gralloc0 allocation between marlin Vulkan and Go GLES.
// Only the final validation uses glReadPixels. No pixel upload or staging image.
#include <stddef.h>
#include <stdatomic.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

typedef struct AHardwareBuffer GoAHB;
typedef struct {
    uint32_t width, height, layers, format;
    uint64_t usage;
    uint32_t stride, rfu0;
    uint64_t rfu1;
} GoDesc;
_Static_assert(sizeof(GoDesc) == 40, "AHB descriptor ABI");

// Android 7.1.1 system/window.h. The wrapper makes EGL see a real
// ANativeWindowBuffer, never an AHardwareBuffer masquerading as one.
typedef struct GoBase GoBase;
struct GoBase {
    int magic, version;
    void *reserved[4];
    void (*inc)(GoBase *);
    void (*dec)(GoBase *);
};
typedef struct {
    GoBase base;
    int width, height, stride, format, usage;
    void *reserved[2];
    const void *handle;
    void *reserved_proc[8];
} GoNative;
_Static_assert(offsetof(GoNative, handle) == (sizeof(void *) == 8 ? 96 : 60), "native buffer offset");
_Static_assert(sizeof(GoNative) == (sizeof(void *) == 8 ? 168 : 96), "native buffer size");

typedef struct {
    GoNative native;
    atomic_uint refs;
    GoAHB *buffer;
    void (*release)(GoAHB *);
} GoShared;

static void share_inc(GoBase *base) {
    GoShared *s = (GoShared *)base;
    atomic_fetch_add_explicit(&s->refs, 1, memory_order_relaxed);
}
static void share_dec(GoBase *base) {
    GoShared *s = (GoShared *)base;
    if (atomic_fetch_sub_explicit(&s->refs, 1, memory_order_acq_rel) == 1) {
        s->release(s->buffer);
        free(s);
    }
}

static GoShared *share_allocate(void *bridge, uint32_t width, uint32_t height) {
    typedef int (*Alloc)(const GoDesc *, GoAHB **);
    typedef void (*Describe)(GoAHB *, GoDesc *);
    typedef const void *(*Handle)(GoAHB *);
    typedef void (*Release)(GoAHB *);
    Alloc alloc = (Alloc)dlsym(bridge, "AHardwareBuffer_allocate");
    Describe describe = (Describe)dlsym(bridge, "AHardwareBuffer_describe");
    Handle handle = (Handle)dlsym(bridge, "AHardwareBuffer_getNativeHandle");
    Release release = (Release)dlsym(bridge, "AHardwareBuffer_release");
    if (!alloc || !describe || !handle || !release) return NULL;

    GoShared *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    GoDesc d = {.width=width, .height=height, .layers=1, .format=1, .usage=0x300};
    int err = alloc(&d, &s->buffer);
    if (err || !s->buffer) { fprintf(stderr, "share.allocate=%d\n", err); free(s); return NULL; }
    atomic_init(&s->refs, 1);
    s->release = release;
    describe(s->buffer, &d);
    s->native = (GoNative){
        .base={.magic=0x5f626672, .version=sizeof(GoNative), .inc=share_inc, .dec=share_dec},
        .width=d.width, .height=d.height, .stride=d.stride, .format=d.format, .usage=(int)d.usage,
        .handle=handle(s->buffer)};
    if (!s->native.handle || d.width != width || d.height != height || d.stride < d.width ||
            d.format != 1 || d.layers != 1 || d.usage != 0x300) {
        share_dec(&s->native.base);
        return NULL;
    }
    printf("share.gralloc=%ux%u stride=%u usage=0x%llx\n", d.width, d.height, d.stride,
           (unsigned long long)d.usage);
    return s;
}

typedef struct {
    EGLDisplay display;
    EGLContext context;
    EGLSurface surface;
    EGLImageKHR image;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image;
    GLuint tex, fbo;
} GoEGL;

static int share_egl(GoEGL *e, GoShared *s) {
    EGLDisplay d = e->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    REQUIRE(d != EGL_NO_DISPLAY && eglInitialize(d, NULL, NULL), "EGL init failed");
    const EGLint cfg[] = {EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,
        EGL_RED_SIZE,8, EGL_GREEN_SIZE,8, EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_NONE};
    EGLConfig c;
    EGLint n;
    REQUIRE(eglChooseConfig(d, cfg, &c, 1, &n) && n == 1, "No EGL pbuffer config");
    const EGLint pb[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    const EGLint ctx[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    e->surface = eglCreatePbufferSurface(d, c, pb);
    e->context = eglCreateContext(d, c, EGL_NO_CONTEXT, ctx);
    REQUIRE(e->surface && e->context && eglMakeCurrent(d, e->surface, e->surface, e->context),
            "Cannot make EGL context current");
    printf("share.gles=%s\n", glGetString(GL_RENDERER));
    const char *ext = eglQueryString(d, EGL_EXTENSIONS);
    REQUIRE(ext && strstr(ext, "EGL_ANDROID_image_native_buffer"), "No native EGLImage support");
    PFNEGLCREATEIMAGEKHRPROC create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    e->destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target =
        (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    REQUIRE(target && create_image && e->destroy_image, "Missing EGL image entry point");
    e->image = create_image(d, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, &s->native, NULL);
    if (e->image == EGL_NO_IMAGE_KHR) {
        fprintf(stderr, "share.eglCreateImageKHR=0x%x\n", eglGetError());
        return 1;
    }
    glGenTextures(1, &e->tex);
    glBindTexture(GL_TEXTURE_2D, e->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    target(GL_TEXTURE_2D, e->image);
    REQUIRE(glGetError() == GL_NO_ERROR, "EGL image texture binding failed");
    glGenFramebuffers(1, &e->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, e->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, e->tex, 0);
    REQUIRE(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "EGL image FBO incomplete");
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    REQUIRE(glGetError() == GL_NO_ERROR, "Sentinel clear failed");
    return 0;
}

static int share_read(const GoShared *s, const char *label, int split, unsigned r, unsigned g, unsigned b) {
    unsigned width = s->native.width, height = s->native.height;
    size_t bytes = (size_t)width * height * 4;
    unsigned char *pixels = malloc(bytes);
    REQUIRE(pixels, "No readback memory");
    memset(pixels, 0x5a, bytes);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    REQUIRE(glGetError() == GL_NO_ERROR, "glReadPixels failed");
    unsigned bad = 0;
    for (size_t i = 0; i < bytes; i += 4) {
        int swap = split && (i / 4) % width >= width / 2;
        if (pixels[i] != (swap ? g : r) || pixels[i+1] != (swap ? r : g) ||
                pixels[i+2] != b || pixels[i+3] != 255) ++bad;
    }
    printf("share.%s.rgba=%02x%02x%02x%02x mismatches=%u/%u\n", label,
            pixels[0], pixels[1], pixels[2], pixels[3], bad, width * height);
    free(pixels);
    glFinish();
    return bad != 0;
}

static int share_ahb(Driver *driver, void *bridge, int large) {
    const uint32_t width = large ? 1001 : 64, height = large ? 733 : 64;
    VkApplicationInfo app = {.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName="go-share", .apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ic = {.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo=&app};
    VkInstance instance;
    CHECK(driver->create(&ic, NULL, &instance));
    PFN_vkGetInstanceProcAddr get = driver->get;
    LOAD(vkDestroyInstance);
    LOAD(vkEnumeratePhysicalDevices);
    LOAD(vkEnumerateDeviceExtensionProperties);
    LOAD(vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD(vkCreateDevice);
    LOAD(vkGetDeviceProcAddr);
    VkPhysicalDevice gpu;
    uint32_t count = 1;
    CHECK(vkEnumeratePhysicalDevices(instance, &count, &gpu));
    REQUIRE(count == 1, "No physical device");
    VkExtensionProperties list[512];
    count = 512;
    CHECK(vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, list));
    const char *ext[] = {VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
                         VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME};
    REQUIRE(has(list,count,ext[0]) && has(list,count,ext[1]), "Missing AHB or foreign queue extension");

    VkQueueFamilyProperties q[32];
    count = 32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, q);
    uint32_t family = 0;
    while (family < count && !(q[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    REQUIRE(family < count, "Missing graphics queue");
    const float priority = 1;
    VkDeviceQueueCreateInfo qi = {.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family, .queueCount=1, .pQueuePriorities=&priority};
    VkDeviceCreateInfo dc = {.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount=1,
        .pQueueCreateInfos=&qi, .enabledExtensionCount=2, .ppEnabledExtensionNames=ext};
    VkDevice dev;
    CHECK(vkCreateDevice(gpu, &dc, NULL, &dev));
#define SHARE_LOAD(fn) PFN_##fn fn = (PFN_##fn)vkGetDeviceProcAddr(dev, #fn); REQUIRE(fn, "Missing " #fn)
    SHARE_LOAD(vkGetAndroidHardwareBufferPropertiesANDROID);
    SHARE_LOAD(vkCreateImage);
    SHARE_LOAD(vkAllocateMemory);
    SHARE_LOAD(vkBindImageMemory);
    SHARE_LOAD(vkGetDeviceQueue);
    SHARE_LOAD(vkCreateCommandPool);
    SHARE_LOAD(vkAllocateCommandBuffers);
    SHARE_LOAD(vkBeginCommandBuffer);
    SHARE_LOAD(vkCmdPipelineBarrier);
    SHARE_LOAD(vkCmdClearColorImage);
    SHARE_LOAD(vkEndCommandBuffer);
    SHARE_LOAD(vkQueueSubmit);
    SHARE_LOAD(vkQueueWaitIdle);
    SHARE_LOAD(vkDestroyCommandPool);
    SHARE_LOAD(vkDestroyImage);
    SHARE_LOAD(vkFreeMemory);
    SHARE_LOAD(vkDestroyDevice);
    SHARE_LOAD(vkCreateImageView);
    SHARE_LOAD(vkDestroyImageView);
    SHARE_LOAD(vkCreateRenderPass);
    SHARE_LOAD(vkDestroyRenderPass);
    SHARE_LOAD(vkCreateFramebuffer);
    SHARE_LOAD(vkDestroyFramebuffer);
    SHARE_LOAD(vkCmdBeginRenderPass);
    SHARE_LOAD(vkCmdClearAttachments);
    SHARE_LOAD(vkCmdEndRenderPass);
#undef SHARE_LOAD

    GoShared *s = share_allocate(bridge, width, height);
    REQUIRE(s, "AHB allocation failed");
    int (*prepare)(GoAHB *) = (int (*)(GoAHB *))dlsym(bridge, "go_prepare_marlin");
    REQUIRE(prepare && !prepare(s->buffer), "Unsupported gralloc layout or bridge");
    VkAndroidHardwareBufferFormatPropertiesANDROID fmt = {
        .sType=VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID};
    VkAndroidHardwareBufferPropertiesANDROID props = {
        .sType=VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, .pNext=&fmt};
    CHECK(vkGetAndroidHardwareBufferPropertiesANDROID(dev, s->buffer, &props));
    printf("share.ahb.format=%d features=0x%x size=%llu memoryTypes=0x%x\n", fmt.format,
           fmt.formatFeatures, (unsigned long long)props.allocationSize, props.memoryTypeBits);
    REQUIRE(fmt.format == VK_FORMAT_R8G8B8A8_UNORM && props.memoryTypeBits &&
            props.allocationSize >= width * height * 4, "Unusable AHB properties");
    VkExternalMemoryImageCreateInfo external = {.sType=VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID};
    VkImageCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext=&external,
        .imageType=VK_IMAGE_TYPE_2D, .format=fmt.format, .extent={width,height,1},
        .mipLevels=1, .arrayLayers=1, .samples=VK_SAMPLE_COUNT_1_BIT, .tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE, .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED};
    VkImage image;
    CHECK(vkCreateImage(dev, &ci, NULL, &image));
    VkMemoryDedicatedAllocateInfo dedicated = {.sType=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image=image};
    VkImportAndroidHardwareBufferInfoANDROID import = {
        .sType=VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
        .pNext=&dedicated, .buffer=s->buffer};
    VkMemoryAllocateInfo ai = {.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext=&import,
        .allocationSize=props.allocationSize, .memoryTypeIndex=(uint32_t)__builtin_ctz(props.memoryTypeBits)};
    VkDeviceMemory memory;
    CHECK(vkAllocateMemory(dev, &ai, NULL, &memory));
    CHECK(vkBindImageMemory(dev, image, memory, 0));
    puts("share.ahb.imported=1");

    GoEGL e = {0};
    REQUIRE(!share_egl(&e, s) && !share_read(s, "gles_blue", 0, 0, 0, 255), "GLES control failed");
    VkQueue queue;
    vkGetDeviceQueue(dev, family, 0, &queue);
    VkCommandPoolCreateInfo poolinfo = {.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex=family};
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(dev, &poolinfo, NULL, &pool));
    VkCommandBufferAllocateInfo allocinfo = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool, .level=VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount=2};
    VkCommandBuffer cmd[2];
    CHECK(vkAllocateCommandBuffers(dev, &allocinfo, cmd));

    // The odd-sized test forces row padding. Use a render pass and a second
    // clear across only the right half to detect stride and offset errors.
    VkImageView view = VK_NULL_HANDLE;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer fbo = VK_NULL_HANDLE;
    VkImageLayout layout = large ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL :
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    VkPipelineStageFlags stage = large ? VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT :
                                         VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkAccessFlags write = large ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
    if (large) {
        VkImageViewCreateInfo vi = {.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image=image,
            .viewType=VK_IMAGE_VIEW_TYPE_2D, .format=fmt.format,
            .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
        CHECK(vkCreateImageView(dev, &vi, NULL, &view));
        VkAttachmentDescription color = {.format=fmt.format, .samples=VK_SAMPLE_COUNT_1_BIT,
            .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp=VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout=layout, .finalLayout=layout};
        VkAttachmentReference ref = {.attachment=0, .layout=layout};
        VkSubpassDescription subpass = {.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,
            .colorAttachmentCount=1, .pColorAttachments=&ref};
        VkRenderPassCreateInfo rp = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
            .attachmentCount=1, .pAttachments=&color, .subpassCount=1, .pSubpasses=&subpass};
        CHECK(vkCreateRenderPass(dev, &rp, NULL, &pass));
        VkFramebufferCreateInfo fi = {.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass=pass, .attachmentCount=1, .pAttachments=&view, .width=width, .height=height, .layers=1};
        CHECK(vkCreateFramebuffer(dev, &fi, NULL, &fbo));
    }
    int mismatch = 0;
    for (unsigned i = 0; i < 2; ++i) {
        VkCommandBufferBeginInfo bi = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        CHECK(vkBeginCommandBuffer(cmd[i], &bi));
        VkImageMemoryBarrier barrier = {.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT, .dstQueueFamilyIndex=family,
            .oldLayout=VK_IMAGE_LAYOUT_UNDEFINED, .newLayout=layout,
            .dstAccessMask=write, .image=image,
            .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
        vkCmdPipelineBarrier(cmd[i], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, stage,
                             0, 0, NULL, 0, NULL, 1, &barrier);
        VkClearColorValue color = {.float32={(float)(1-i),(float)i,0,1}};
        if (large) {
            VkClearValue first = {.color=color};
            VkRenderPassBeginInfo begin = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                .renderPass=pass, .framebuffer=fbo, .renderArea={{0,0},{width,height}},
                .clearValueCount=1, .pClearValues=&first};
            VkClearAttachment other = {.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,
                .clearValue.color.float32={(float)i,(float)(1-i),0,1}};
            VkClearRect right = {.rect={{(int32_t)(width/2),0},{width-width/2,height}}, .layerCount=1};
            vkCmdBeginRenderPass(cmd[i], &begin, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdClearAttachments(cmd[i], 1, &other, 1, &right);
            vkCmdEndRenderPass(cmd[i]);
        } else {
            vkCmdClearColorImage(cmd[i], image, layout, &color, 1, &barrier.subresourceRange);
        }
        barrier.srcQueueFamilyIndex = family;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
        barrier.oldLayout = layout;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcAccessMask = write;
        barrier.dstAccessMask = 0;
        vkCmdPipelineBarrier(cmd[i], stage, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                             0, 0, NULL, 0, NULL, 1, &barrier);
        CHECK(vkEndCommandBuffer(cmd[i]));
        VkSubmitInfo submit = {.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount=1, .pCommandBuffers=&cmd[i]};
        CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        CHECK(vkQueueWaitIdle(queue));
        mismatch |= share_read(s, i ? "vulkan_green" : "vulkan_red", large, 255 * (1-i), 255 * i, 0);
    }
    glDeleteFramebuffers(1, &e.fbo);
    glDeleteTextures(1, &e.tex);
    REQUIRE(e.destroy_image(e.display, e.image), "EGL image teardown failed");
    eglMakeCurrent(e.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(e.display, e.context);
    eglDestroySurface(e.display, e.surface);
    eglTerminate(e.display);
    vkDestroyCommandPool(dev, pool, NULL);
    if (large) {
        vkDestroyFramebuffer(dev, fbo, NULL);
        vkDestroyRenderPass(dev, pass, NULL);
        vkDestroyImageView(dev, view, NULL);
    }
    vkDestroyImage(dev, image, NULL);
    vkFreeMemory(dev, memory, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
    share_dec(&s->native.base);
    puts(mismatch ? "share.vulkan_to_gles=FAIL" : "share.vulkan_to_gles=PASS");
    return mismatch;
}
