#include "layout.h"
#include <cassert>

int main() {
    MovieFormat format;
    assert(format.choice == Auto && format.current() == Mono);
    format.detect(HalfSbs);
    assert(format.current() == HalfSbs && !format.reverse());
    format.cycle(-1);
    assert(format.choice == Mono);
    format.detect(FullTb | 8);
    assert(format.current() == Mono && !format.reverse());
    format.cycle(1);
    assert(format.choice == Auto && format.current() == FullTb && format.reverse());
    format.cycle(1);
    assert(format.current() == HalfSbs && !format.reverse());
    for (int i = 1; i < Count; ++i) format.cycle(1);
    assert(format.choice == Auto);
    format = {};
    format.detect(-1);
    assert(format.current() == Mono && !format.reverse());
    format.detect(FullSbs);
    assert(format.current() == FullSbs);

    for (int mode=Mono; mode<=FullTb; ++mode) {
        Layout layout = Layout(mode);
        int width = layout == FullSbs ? 3840 : 1920;
        int height = layout == FullTb ? 2160 : 1080;
        auto left = eyeCrop(layout, 0, width, height);
        auto right = eyeCrop(layout, 1, width, height);
        assert(left.width == 1920 && left.height == 1080);
        assert(right.width == left.width && right.height == left.height);
        assert(left.x == 0 && left.y == 0);
        assert(right.x + right.w == 1 && right.y + right.h == 1);
        if (layout == Mono) assert(left.w == 1 && left.h == 1);
        else if (layout == HalfSbs || layout == FullSbs)
            assert(left.w == right.x && right.x == 0.5 && left.h == 1);
        else assert(left.h == right.y && right.y == 0.5 && left.w == 1);
    }
}
