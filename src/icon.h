// The picture of our app on the phone: a television with a play button, white on red. No Windows or game code here
// (tests/icon_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace icon {

constexpr int kSize = 128;  // as the icon it stands in for

struct Colour {
    float red, green, blue;  // 0 to 1, as a screen takes them
};

inline Colour mixed(const Colour& a, const Colour& b, float part) {
    return {a.red + (b.red - a.red) * part, a.green + (b.green - a.green) * part, a.blue + (b.blue - a.blue) * part};
}

// How far a point is outside a shape, in pixels; less than 0 inside it.
inline float fromBox(float x, float y, float left, float top, float right, float bottom, float round) {
    const float across = std::abs(x - (left + right) / 2) - (right - left) / 2 + round;
    const float down = std::abs(y - (top + bottom) / 2) - (bottom - top) / 2 + round;
    return std::hypot(std::max(across, 0.0f), std::max(down, 0.0f)) + std::min(std::max(across, down), 0.0f) - round;
}
inline float fromLine(float x, float y, float x1, float y1, float x2, float y2, float thick) {
    const float wide = x2 - x1, high = y2 - y1;
    const float part = std::clamp(((x - x1) * wide + (y - y1) * high) / (wide * wide + high * high), 0.0f, 1.0f);
    return std::hypot(x - x1 - wide * part, y - y1 - high * part) - thick / 2;
}
inline float fromPlay(float x, float y) {
    constexpr float kLeft = 106, kRight = 160, kMiddle = 150, kHalf = 32;
    const float slope = std::hypot(kRight - kLeft, kHalf);
    const float side = ((x - kLeft) * kHalf + (std::abs(y - kMiddle) - kHalf) * (kRight - kLeft)) / slope;
    return std::max(kLeft - x, side);
}

inline float covers(float away) { return std::clamp(0.5f - away, 0.0f, 1.0f); }

inline Colour at(int column, int row) {
    constexpr Colour kTop{1.00f, 0.25f, 0.28f}, kBottom{0.78f, 0.02f, 0.10f}, kWhite{1, 1, 1};
    constexpr float kPlanned = 1 / 0.38f;  // the television is planned larger than it is drawn
    const float x = 128 + (float(column) + 0.5f - kSize / 2.0f) * kPlanned, y = 133 + (float(row) + 0.5f - kSize / 2.0f) * kPlanned;
    const Colour back = mixed(kTop, kBottom, (float(row) + 0.5f) / kSize);
    const float television = std::min({fromBox(x, y, 44, 92, 212, 208, 22), fromLine(x, y, 128, 94, 92, 50, 11), fromLine(x, y, 128, 94, 164, 50, 11)});
    const Colour drawn = mixed(back, kWhite, covers(television / kPlanned));
    return mixed(drawn, back, covers(fromPlay(x, y) / kPlanned));
}

inline uint32_t pixel(int column, int row) {
    const Colour colour = at(column, row);
    const auto byte = [](float part) { return uint32_t(std::lround(std::clamp(part, 0.0f, 1.0f) * 255)); };
    const float x = float(column) + 0.5f, y = float(row) + 0.5f;
    const float round = covers(std::hypot(x - kSize / 2.0f, y - kSize / 2.0f) - kSize / 2.0f + 1);
    return byte(round) << 24 | byte(colour.blue) << 16 | byte(colour.green) << 8 | byte(colour.red);
}

}  // namespace icon
