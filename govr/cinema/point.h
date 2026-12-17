#pragma once
#include <cmath>

// The HUD is head-locked, pitched down six degrees and 55 degrees wide.
// Ignore translation on the Go's orientation-only remote. Highlight the
// nearest of three rows instead of refreshing an Android bitmap every frame.
enum class Target { None, Film, Play, Format };
inline Target pointAtMenu(float x, float y, float z) {
    constexpr float radians = 3.14159265f / 180;
    const float s = std::sin(6 * radians), c = std::cos(6 * radians);
    const float forward = -z*c - y*s;
    const float up = y*c - z*s;
    if (!(forward > 0) || std::abs(x) > forward * std::tan(24 * radians))
        return Target::None;
    const float slope = up / std::hypot(x, forward);
    if (!(std::abs(slope) < 0.16f)) return Target::None;
    if (slope > 0.05f) return Target::Film;
    if (slope < -0.05f) return Target::Format;
    return Target::Play;
}
