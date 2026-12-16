#include "point.h"
#include <cassert>
int main() {
    assert(pointAtMenu(0, 0, -1) == Target::Film);
    assert(pointAtMenu(0, -0.105f, -1) == Target::Play);
    assert(pointAtMenu(0.2f, -0.21f, -1) == Target::Format);
    assert(pointAtMenu(0, 0, 1) == Target::None);
    assert(pointAtMenu(0, 0, 0) == Target::None);
    assert(pointAtMenu(0.8f, 0, -1) == Target::None);
    assert(pointAtMenu(0, 0.5f, -1) == Target::None);
    assert(pointAtMenu(0, -0.45f, -1) == Target::None);
}
