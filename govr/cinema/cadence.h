#pragma once
// Compare the distance to an integer number of display ticks per frame.
// Prefer 60 on ties and unknown metadata. Playback speed and audio stay native.
constexpr int refreshHz(int milliFps) {
    if (milliFps < 1000 || milliFps > 240000) return 60;
    auto error = [=](int rate) {
        int ticks = (rate * 1000 + milliFps / 2) / milliFps;
        int diff = rate * 1000 - (ticks ? ticks : 1) * milliFps;
        return diff < 0 ? -diff : diff;
    };
    return error(72) < error(60) ? 72 : 60;
}
