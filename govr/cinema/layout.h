#pragma once

enum Layout { Mono, HalfSbs, FullSbs, HalfTb, FullTb, Sphere, SphereTb, HalfSphereSbs, Count };
struct Crop {
    int width, height;   // aspect ratio for one eye after unsqueezing
    float x, y, w, h;   // rectangle in the original video
};

constexpr Crop eyeCrop(Layout layout, int eye, int width, int height) {
    bool horizontal = layout == HalfSbs || layout == FullSbs;
    bool vertical = layout == HalfTb || layout == FullTb;
    return {layout == FullSbs ? width/2 : width, layout == FullTb ? height/2 : height,
            horizontal ? eye*0.5f : 0, vertical ? eye*0.5f : 0,
            horizontal ? 0.5f : 1, vertical ? 0.5f : 1};
}
