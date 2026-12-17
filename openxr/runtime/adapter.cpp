// Build against the pinned HyperXR runtime in one translation unit so we can
// coordinate session state without changing the upstream source tree.
#define xrNegotiateLoaderRuntimeInterface hyperNegotiate
#include "vk.h"
#include "build/runtime_go.cpp"
#undef xrNegotiateLoaderRuntimeInterface
#include <android/log.h>
#include "../subrect.h"

bool pacificActivity(JavaVM *, jobject);
bool pacificSyncSurface();
bool pacificSubmitFailed();
XrTime pacificPrediction(XrTime previous);

namespace {
#include "vk_entries.h"

constexpr ExtDesc enabled[] = {
    {XR_KHR_VULKAN_ENABLE_EXTENSION_NAME, XR_KHR_vulkan_enable_SPEC_VERSION},
    {XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME, XR_KHR_vulkan_enable2_SPEC_VERSION},
    {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, XR_KHR_android_create_instance_SPEC_VERSION},
    {XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME, XR_KHR_opengl_es_enable_SPEC_VERSION},
    {XR_KHR_CONVERT_TIMESPEC_TIME_EXTENSION_NAME, XR_KHR_convert_timespec_time_SPEC_VERSION}
};

XRAPI_ATTR XrResult XRAPI_CALL goEnumerateInstanceExtensionProperties(const char *layer, uint32_t capacity,
                                                           uint32_t *count, XrExtensionProperties *props) {
    if (layer && *layer) return XR_ERROR_API_LAYER_NOT_PRESENT;
    if (!count) return XR_ERROR_VALIDATION_FAILURE;
    *count = sizeof(enabled) / sizeof(enabled[0]);
    if (!capacity) return XR_SUCCESS;
    if (capacity < *count || !props) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < *count; ++i) {
        if (props[i].type != XR_TYPE_EXTENSION_PROPERTIES) return XR_ERROR_VALIDATION_FAILURE;
        copyStr(props[i].extensionName, XR_MAX_EXTENSION_NAME_SIZE, enabled[i].name);
        props[i].extensionVersion = enabled[i].version;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL goCreateInstance(const XrInstanceCreateInfo *ci, XrInstance *out) {
    if (!ci || !out || ci->type != XR_TYPE_INSTANCE_CREATE_INFO) return XR_ERROR_VALIDATION_FAILURE;
    if (gInstance) return XR_ERROR_LIMIT_REACHED;
    if (ci->enabledExtensionCount && !ci->enabledExtensionNames) return XR_ERROR_VALIDATION_FAILURE;
    bool vulkan = false, gles = false;
    for (uint32_t i = 0; i < ci->enabledExtensionCount; ++i) {
        const char *name = ci->enabledExtensionNames[i];
        if (!name) return XR_ERROR_VALIDATION_FAILURE;
        if (!strcmp(name, XR_KHR_VULKAN_ENABLE_EXTENSION_NAME) ||
            !strcmp(name, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME)) vulkan = true;
        if (!strcmp(name, XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME)) gles = true;
        bool supported = false;
        for (const auto &ext : enabled)
            if (!strcmp(ext.name, ci->enabledExtensionNames[i])) supported = true;
        if (!supported) return XR_ERROR_EXTENSION_NOT_PRESENT;
    }
    if (vulkan && gles) return XR_ERROR_VALIDATION_FAILURE;
    for (auto n = reinterpret_cast<const XrBaseInStructure *>(ci->next); n; n = n->next) {
        if (n->type != XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR) continue;
        auto a = reinterpret_cast<const XrInstanceCreateInfoAndroidKHR *>(n);
        XrResult r = XR_ERROR_INITIALIZATION_FAILED;
        if (go_vk::select(vulkan) && pacificActivity(static_cast<JavaVM *>(a->applicationVM), static_cast<jobject>(a->applicationActivity)))
            r = CreateInstance(ci, out);
        if (XR_FAILED(r)) hxp::trackerStop();
        return r;
    }
    return XR_ERROR_INITIALIZATION_FAILED;
}

XRAPI_ATTR XrResult XRAPI_CALL goGetInstanceProperties(XrInstance h, XrInstanceProperties *p) {
    XrResult r = GetInstanceProperties(h, p);
    if (XR_SUCCEEDED(r)) copyStr(p->runtimeName, sizeof(p->runtimeName), "Pacific XR (HyperXR)");
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goGetSystemProperties(XrInstance h, XrSystemId id, XrSystemProperties *p) {
    XrResult r = GetSystemProperties(h, id, p);
    if (XR_SUCCEEDED(r)) {
        copyStr(p->systemName, sizeof(p->systemName), "Oculus Go (pacific)");
        p->graphicsProperties.maxLayerCount = 1;
        for (auto n = reinterpret_cast<XrBaseOutStructure *>(p->next); n; n = n->next)
            if (n->type == XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT)
                reinterpret_cast<XrSystemHandTrackingPropertiesEXT *>(n)->supportsHandTracking = XR_FALSE;
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goEnumerateViewConfigurationViews(XrInstance h, XrSystemId id, XrViewConfigurationType type,
                                                     uint32_t cap, uint32_t *count, XrViewConfigurationView *views) {
    XrResult r = EnumerateViewConfigurationViews(h, id, type, cap, count, views);
    if (XR_SUCCEEDED(r) && cap)
        for (uint32_t i = 0; i < *count; ++i) views[i].maxSwapchainSampleCount = 1;
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goEnumerateEnvironmentBlendModes(XrInstance h, XrSystemId id, XrViewConfigurationType type,
                                                    uint32_t cap, uint32_t *count, XrEnvironmentBlendMode *modes) {
    XrResult r = EnumerateEnvironmentBlendModes(h, id, type, 0, count, nullptr);
    if (XR_FAILED(r)) return r;
    *count = 1;
    if (cap && !modes) return XR_ERROR_VALIDATION_FAILURE;
    if (cap) modes[0] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL goPollEvent(XrInstance h, XrEventDataBuffer *ev) {
    Instance *inst = asInstance(h);
    Session *s = inst ? inst->session : nullptr;
    if (s && !s->exitRequested && !pacificSyncSurface()) {
        // Keep READY queued until native presentation can start. Deliver
        // earlier IDLE and interaction events even while the app is paused.
        if (s->state == XR_SESSION_STATE_READY && inst->eventCount) {
            const auto &next = inst->events[inst->eventHead];
            if (next.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED &&
                reinterpret_cast<const XrEventDataSessionStateChanged *>(&next)->state == XR_SESSION_STATE_READY)
                return XR_EVENT_UNAVAILABLE;
        }
        if (s->running && s->state != XR_SESSION_STATE_STOPPING) {
            if (s->state == XR_SESSION_STATE_FOCUSED) setState(s, XR_SESSION_STATE_VISIBLE);
            if (s->state == XR_SESSION_STATE_VISIBLE) setState(s, XR_SESSION_STATE_SYNCHRONIZED);
            setState(s, XR_SESSION_STATE_STOPPING);
        }
    }
    return PollEvent(h, ev);
}

XRAPI_ATTR XrResult XRAPI_CALL goAttachSessionActionSets(XrSession h, const XrSessionActionSetsAttachInfo *info) {
    XrResult r = AttachSessionActionSets(h, info);
    // No Android input hook. Do not expose the phone backend's synthetic poses.
    if (XR_SUCCEEDED(r)) {
        Session *s = asSession(h);
        s->profile = s->handProfile = XR_NULL_PATH;
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goWaitFrame(XrSession h, const XrFrameWaitInfo *info, XrFrameState *state) {
    Session *s = asSession(h);
    if (!s) return XR_ERROR_HANDLE_INVALID;
    XrTime previous = s->lastPredicted;
    XrResult r = WaitFrame(h, info, state);
    if (XR_SUCCEEDED(r)) {
        // Keep HyperXR's wait/notify logic but expose VrApi's prediction.
        XrTime prediction = pacificPrediction(previous);
        if (prediction) state->predictedDisplayTime = s->lastPredicted = prediction;
        else state->shouldRender = XR_FALSE;
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goEndFrame(XrSession h, const XrFrameEndInfo *info) {
    if (!asSession(h)) return XR_ERROR_HANDLE_INVALID;
    if (!info || info->type != XR_TYPE_FRAME_END_INFO) return XR_ERROR_VALIDATION_FAILURE;
    if (info->environmentBlendMode != XR_ENVIRONMENT_BLEND_MODE_OPAQUE)
        return XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
    if (info->layerCount > 1) return XR_ERROR_LAYER_LIMIT_EXCEEDED;
    if (info->layerCount) {
        if (!info->layers || !info->layers[0] || info->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION)
            return XR_ERROR_LAYER_INVALID;
        const auto *projection = reinterpret_cast<const XrCompositionLayerProjection *>(info->layers[0]);
        if (!projection->views || projection->viewCount != 2) return XR_ERROR_LAYER_INVALID;
        for (int eye = 0; eye < 2; ++eye) {
            const auto &sub = projection->views[eye].subImage;
            Swapchain *sc = asSwapchain(sub.swapchain);
            if (!sc) return XR_ERROR_HANDLE_INVALID;
            if (sub.imageArrayIndex) return XR_ERROR_VALIDATION_FAILURE;
            if (!pacific::fits(sub.imageRect, sc->width, sc->height))
                return XR_ERROR_SWAPCHAIN_RECT_INVALID;
        }
    }
    XrResult r = EndFrame(h, info);
    if (XR_SUCCEEDED(r) && pacificSubmitFailed()) return XR_ERROR_RUNTIME_FAILURE;
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL goGetInstanceProcAddr(XrInstance h, const char *name, PFN_xrVoidFunction *fn) {
    XrResult r = GetInstanceProcAddr(h, name, fn);
    if (r == XR_ERROR_FUNCTION_UNSUPPORTED) return lookupVK(h, name, fn);
    if (XR_FAILED(r)) return r;
#define REDIRECT(id) if (!strcmp(name, "xr" #id)) *fn = reinterpret_cast<PFN_xrVoidFunction>(go##id)
    REDIRECT(GetInstanceProcAddr);
    REDIRECT(EnumerateInstanceExtensionProperties);
    REDIRECT(CreateInstance);
    REDIRECT(GetInstanceProperties);
    REDIRECT(GetSystemProperties);
    REDIRECT(EnumerateViewConfigurationViews);
    REDIRECT(EnumerateEnvironmentBlendModes);
    REDIRECT(PollEvent);
    REDIRECT(AttachSessionActionSets);
    REDIRECT(WaitFrame);
    REDIRECT(AcquireSwapchainImage);
    REDIRECT(ReleaseSwapchainImage);
    REDIRECT(EndFrame);
#undef REDIRECT
    return r;
}
} // namespace

HX_EXPORT XRAPI_ATTR XrResult XRAPI_CALL xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo *loader,
                                                               XrNegotiateRuntimeRequest *request) {
    XrResult r = hyperNegotiate(loader, request);
    if (XR_SUCCEEDED(r)) request->getInstanceProcAddr = goGetInstanceProcAddr;
    __android_log_print(ANDROID_LOG_INFO, "PacificXR", "Loader negotiation result %d", r);
    return r;
}
