"""Extend only the pinned HyperXR extension table, binding checks and image limits in a build-local copy."""
import sys
from pathlib import Path

text = Path(sys.argv[1]).read_text()

def insert(needle, replacement):
    global text
    if text.count(needle) != 1:
        sys.exit("Unexpected HyperXR source near " + needle)
    text = text.replace(needle, replacement)

insert('const ExtDesc kExtensions[] = {', '''const ExtDesc kExtensions[] = {
    {XR_KHR_VULKAN_ENABLE_EXTENSION_NAME, XR_KHR_vulkan_enable_SPEC_VERSION},
    {XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME, XR_KHR_vulkan_enable2_SPEC_VERSION},''')
insert('if (n->type == XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR) binding = n;',
       '''if (n->type == XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR ||
            n->type == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR) {
            if (binding) return XR_ERROR_VALIDATION_FAILURE;
            binding = n;
        }''')
insert('if (!inst->extGles) return XR_ERROR_VALIDATION_FAILURE;',
       '''if (binding->type == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR) {
            if (!extEnabled(inst, XR_KHR_VULKAN_ENABLE_EXTENSION_NAME) &&
                !extEnabled(inst, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME))
                return XR_ERROR_VALIDATION_FAILURE;
        } else if (!inst->extGles) return XR_ERROR_VALIDATION_FAILURE;''')
# Keep GLES and native Vulkan limits intact. The API 25 gralloc adapter
# only accepts the validated Go eye dimensions. Report that before allocation.
for field in ("maxSwapchainImageWidth", "maxSwapchainImageHeight",
              "maxImageRectWidth", "maxImageRectHeight"):
    insert(field + " = 4096;", field + " = go_vk::maxExtent();")
Path(sys.argv[2]).write_text(text)
