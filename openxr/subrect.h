#pragma once

#include <openxr/openxr.h>
#include <VrApi_Helpers.h>

namespace pacific {

// Validate before HyperXR computes x + width and y + height in int32.
inline bool fits(const XrRect2Di& r, uint32_t width, uint32_t height) {
    return r.offset.x >= 0 && r.offset.y >= 0 &&
           r.extent.width > 0 && r.extent.height > 0 &&
           int64_t(r.offset.x) + r.extent.width <= width &&
           int64_t(r.offset.y) + r.extent.height <= height;
}

// The Go compositor receives upper-left images on both Vulkan paths.
// Flip T / Q to 1 - T / Q before placing the subimage in its rectangle.
inline void flipVulkanY(ovrMatrix4f &matrix) {
    auto &m = matrix.M;
    for (int j = 0; j < 4; ++j) m[1][j] = m[2][j] - m[1][j];
}

// Both XR_KHR_opengl_es_enable and VrApi use the bottom-left as origin.
// Scope the ordinary full-eye projection to a validated subimage, preserving
// the projective denominator Q and the SDK's depth conversion in row 3.
inline void mapEye(ovrLayerProjection2& layer, int eye, const XrRect2Di& r,
                   int width, int height) {
    if (!r.offset.x && !r.offset.y && r.extent.width == width && r.extent.height == height)
        return;
    auto& texture = layer.Textures[eye];
    auto& uv = texture.TextureRect;
    uv = {float(r.offset.x) / width, float(r.offset.y) / height,
          float(r.extent.width) / width, float(r.extent.height) / height};
    auto& m = texture.TexCoordsFromTanAngles.M;
    // S' / Q = x + width * S / Q, and likewise for T.
    for (int j = 0; j < 4; ++j) {
        m[0][j] = uv.width * m[0][j] + uv.x * m[2][j];
        m[1][j] = uv.height * m[1][j] + uv.y * m[2][j];
    }
    layer.Header.Flags |= VRAPI_FRAME_LAYER_FLAG_CLIP_TO_TEXTURE_RECT;
}

} // namespace pacific
