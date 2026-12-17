// Host-only math tests using the same inlined VrApi projection as the headset.
#include "subrect.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void near(float actual, float expected) {
    assert(fabsf(actual - expected) < 2e-6f);
}

static void check(int eye, int width, int height, XrRect2Di rect, bool vulkan) {
    assert(pacific::fits(rect, width, height));
    auto layer = vrapi_DefaultLayerProjection2();
    layer.Header.Flags |= VRAPI_FRAME_LAYER_FLAG_INHIBIT_SRGB_FRAMEBUFFER;
    auto& texture = layer.Textures[eye];
    // Asymmetric FOV catches transformations that assume a centered lens.
    const float left = -0.91f, right = 1.07f, bottom = -1.18f, top = 0.92f;
    auto projection = ovrMatrix4f_CreateProjection(left*0.1f, right*0.1f,
                                                   bottom*0.1f, top*0.1f, 0.1f, 0);
    texture.TexCoordsFromTanAngles = ovrMatrix4f_TanAngleMatrixFromProjection(&projection);
    const auto original = layer;
    if (vulkan) pacific::flipVulkanY(texture.TexCoordsFromTanAngles);
    pacific::mapEye(layer, eye, rect, width, height);

    if (rect.extent.width == width && rect.extent.height == height) {
        assert(layer.Header.Flags == original.Header.Flags);
        if (!vulkan) assert(!memcmp(&layer, &original, sizeof layer));
    } else
        assert(layer.Header.Flags & VRAPI_FRAME_LAYER_FLAG_CLIP_TO_TEXTURE_RECT);
    assert(layer.Header.Flags & VRAPI_FRAME_LAYER_FLAG_INHIBIT_SRGB_FRAMEBUFFER);
    assert(!memcmp(&layer.Textures[1-eye], &original.Textures[1-eye], sizeof texture));
    auto& m = texture.TexCoordsFromTanAngles;
    assert(!memcmp(m.M[2], original.Textures[eye].TexCoordsFromTanAngles.M[2], 2*sizeof m.M[2]));

    auto& clip = texture.TextureRect;
    near(clip.x, float(rect.offset.x) / width);
    near(clip.y, float(rect.offset.y) / height);
    near(clip.width, float(rect.extent.width) / width);
    near(clip.height, float(rect.extent.height) / height);
    for (int j = 0; j <= 4; ++j) {
        for (int i = 0; i <= 4; ++i) {
            const float u = i / 4.f, v = j / 4.f;
            ovrVector4f ray = {left + u*(right-left), bottom + v*(top-bottom), -1, 1};
            auto projected = ovrVector4f_MultiplyMatrix4f(&m, &ray);
            near(projected.x / projected.z, (rect.offset.x + u*rect.extent.width) / width);
            const float imageV = vulkan ? 1.f - v : v;
            near(projected.y / projected.z, (rect.offset.y + imageV*rect.extent.height) / height);
        }
    }
}

int main() {
    for (int eye = 0; eye < 2; ++eye) {
        for (int vulkan = 0; vulkan < 2; ++vulkan) {
            check(eye, 1024, 1024, {{0,0}, {1024,1024}}, vulkan);
            check(eye, 2048, 1024, {{eye*1024,0}, {1024,1024}}, vulkan);
            check(eye, 1024, 2048, {{0,eye*1024}, {1024,1024}}, vulkan);
            check(eye, 1913, 1063, {{147,93}, {805,859}}, vulkan);
        }
    }
    assert(!pacific::fits({{0,0}, {0,1}}, 10, 10));
    assert(!pacific::fits({{0,0}, {1,-1}}, 10, 10));
    assert(!pacific::fits({{-1,0}, {1,1}}, 10, 10));
    assert(!pacific::fits({{0,-1}, {1,1}}, 10, 10));
    assert(!pacific::fits({{1,1}, {10,9}}, 10, 10));
    assert(!pacific::fits({{1,1}, {9,10}}, 10, 10));
    assert(!pacific::fits({{INT_MAX,0}, {1,1}}, 4096, 4096));
    assert(!pacific::fits({{0,1}, {1,INT_MAX}}, 4096, 4096));
    puts("GLES and Vulkan VrApi projection and clip tests passed for full, packed and inset eye rectangles.");
}
