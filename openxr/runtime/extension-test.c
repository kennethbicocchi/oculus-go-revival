// Exercise the actual runtime binary without a JVM, Activity or VR session.
#define XR_EXTENSION_PROTOTYPES
#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    XrNegotiateLoaderInfo loader = {
        XR_LOADER_INTERFACE_STRUCT_LOADER_INFO, XR_LOADER_INFO_STRUCT_VERSION,
        sizeof(loader), 1, XR_CURRENT_LOADER_RUNTIME_VERSION,
        XR_MAKE_VERSION(1, 0, 0), XR_CURRENT_API_VERSION
    };
    XrNegotiateRuntimeRequest runtime = {
        .structType = XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST,
        .structVersion = XR_RUNTIME_INFO_STRUCT_VERSION,
        .structSize = sizeof(runtime)
    };
    assert(xrNegotiateLoaderRuntimeInterface(&loader, &runtime) == XR_SUCCESS);
    PFN_xrVoidFunction fn;
    assert(runtime.getInstanceProcAddr(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", &fn) == XR_SUCCESS);
    PFN_xrEnumerateInstanceExtensionProperties list = (PFN_xrEnumerateInstanceExtensionProperties)fn;

    const char *expected[] = {
        "XR_KHR_android_create_instance", "XR_KHR_opengl_es_enable",
        "XR_KHR_vulkan_enable", "XR_KHR_vulkan_enable2", "XR_KHR_convert_timespec_time"
    };
    enum { N = sizeof(expected) / sizeof(expected[0]) };
    XrExtensionProperties props[N] = {0};
    uint32_t count;
    assert(list(NULL, 0, &count, NULL) == XR_SUCCESS && count == N);
    assert(list("unknown", 0, &count, NULL) == XR_ERROR_API_LAYER_NOT_PRESENT);
    assert(list(NULL, N - 1, &count, props) == XR_ERROR_SIZE_INSUFFICIENT && count == N);
    assert(list(NULL, N, &count, props) == XR_ERROR_VALIDATION_FAILURE);
    for (int i = 0; i < N; ++i) props[i].type = XR_TYPE_EXTENSION_PROPERTIES;
    assert(list(NULL, N, &count, props) == XR_SUCCESS && count == N);
    for (int i = 0; i < N; ++i) {
        int matches = 0;
        for (int j = 0; j < N; ++j)
            if (props[j].extensionVersion && !strcmp(props[j].extensionName, expected[i])) ++matches;
        assert(matches == 1);
    }

    assert(runtime.getInstanceProcAddr(XR_NULL_HANDLE, "xrCreateInstance", &fn) == XR_SUCCESS);
    PFN_xrCreateInstance create = (PFN_xrCreateInstance)fn;
    XrInstance instance = XR_NULL_HANDLE;
    const char *names[] = {expected[0], expected[1], NULL};
    XrInstanceCreateInfo ci = {
        .type = XR_TYPE_INSTANCE_CREATE_INFO,
        .applicationInfo = {.applicationName = "probe", .apiVersion = XR_MAKE_VERSION(1, 0, 0)},
        .enabledExtensionCount = 3
    };
    assert(create(&ci, &instance) == XR_ERROR_VALIDATION_FAILURE);
    ci.enabledExtensionNames = names;
    assert(create(&ci, &instance) == XR_ERROR_VALIDATION_FAILURE);
    names[2] = "XR_MND_headless";
    assert(create(&ci, &instance) == XR_ERROR_EXTENSION_NOT_PRESENT);
    for (int i = 2; i <= 3; ++i) {
        names[2] = expected[i];
        assert(create(&ci, &instance) == XR_ERROR_VALIDATION_FAILURE); // GLES and Vulkan
        names[1] = expected[i];
        ci.enabledExtensionCount = 2;
        assert(create(&ci, &instance) == XR_ERROR_INITIALIZATION_FAILED); // missing Activity
        names[1] = expected[1];
        ci.enabledExtensionCount = 3;
    }
    assert(instance == XR_NULL_HANDLE);
    puts("OpenXR negotiation, extension list and invalid instance tests passed.");
    return 0;
}
