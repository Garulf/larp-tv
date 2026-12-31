// The phone's pictures have rounded corners. Only pixels in those corners need a distance calculation.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rounded {

inline float inside(int width, int height, int x, int y, float radius) {
    if (radius <= 0) return 1;
    const float right = std::max({radius - float(x) - 0.5f, float(x) + 0.5f - float(width) + radius, 0.0f});
    const float down = std::max({radius - float(y) - 0.5f, float(y) + 0.5f - float(height) + radius, 0.0f});
    return std::clamp(radius + 0.5f - std::hypot(right, down), 0.0f, 1.0f);
}

inline uint32_t rgba(uint32_t rgb, uint32_t alpha) {
    return alpha << 24 | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | (rgb >> 16 & 0xFF);
}

inline void copyRow(const uint32_t* from, uint32_t* to, int width, int height, int y, float radius) {
    const int edge = std::clamp(int(std::ceil(radius)), 0, width);
    const int corners = y < edge || y >= height - edge ? edge : 0;
    const auto corner = [&](int x) {
        to[x] = rgba(from[x], uint32_t(std::lround(inside(width, height, x, y, radius) * 255)));
    };
    int x = 0;
    for (; x < corners; ++x) corner(x);
    for (; x < width - corners; ++x) to[x] = rgba(from[x], 255);
    for (; x < width; ++x) corner(x);
}

}  // namespace rounded
