#pragma once

enum Layout { Mono, HalfSbs, FullSbs, HalfTb, FullTb, Sphere, SphereTb, HalfSphereSbs, Auto, Count };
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

// Auto is a selection, never a rendering mode. Manual choices always use left first.
struct MovieFormat {
    Layout choice = Auto;
    Layout detected = Mono;
    bool rightFirst = false;

    void detect(int value) {
        // StereoLayout.java encodes a flat Layout with bit 3 for reversed eye order.
        int mode = value & ~8;
        detected = mode >= Mono && mode <= FullTb ? Layout(mode) : Mono;
        rightFirst = detected != Mono && (value & 8);
    }
    Layout current() const { return choice == Auto ? detected : choice; }
    bool reverse() const { return choice == Auto && rightFirst; }
    void cycle(int direction) {
        // Keep one tap right for Half SBS and one left for Mono from Auto.
        constexpr Layout modes[] = {Auto, HalfSbs, FullSbs, HalfTb, FullTb, Sphere,
                                    SphereTb, HalfSphereSbs, Mono};
        static_assert(sizeof(modes)/sizeof(modes[0]) == Count);
        for (int i = 0; i < Count; ++i) {
            if (choice == modes[i]) {
                choice = modes[(i + Count + direction) % Count];
                return;
            }
        }
    }
};
