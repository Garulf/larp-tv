// A TV that the player placed lacks the part of the game's own TVs that lights up. Its screen is then the one of a TV that is
// off, and that shows only the lowest 9/16 of a picture, stretched to its full height. So the whole picture is squeezed into
// that band. No Windows or game code here (tests/band_test.cpp).
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "glow.h"

namespace band {

constexpr uint32_t topOf(uint32_t height) { return height * 7 / 16; }

// Row Y of the squeezed form of a picture of RGBA bytes; black above the band.
inline void row(const uint8_t* picture, uint32_t width, uint32_t height, uint32_t y, uint8_t* out) {
    const uint32_t top = topOf(height), bytes = width * 4;
    if (y < top) {
        std::memset(out, 0, bytes);
        return;
    }
    const uint32_t first = (y - top) * 16 / 9, second = first + 1 < height ? first + 1 : first;
    const uint8_t *a = picture + size_t(bytes) * first, *b = picture + size_t(bytes) * second;
    for (uint32_t i = 0; i < bytes; ++i) out[i] = uint8_t((a[i] + b[i] + 1) / 2);
}

template <uint32_t Width>
void light(const Glow& glow, const uint8_t* picture, uint32_t height, uint8_t* pixels, uint32_t pitch) {
    const uint64_t black = glow.pixel(0, 0, 0);
    const uint32_t top = topOf(height);
    for (uint32_t y = 0; y < top; ++y)
        std::fill_n(reinterpret_cast<uint64_t*>(pixels + size_t(pitch) * y), Width, black);
    std::array<uint8_t, Width * 4> squeezed;
    for (uint32_t y = top; y < height; ++y) {
        row(picture, Width, height, y, squeezed.data());
        glow.light(squeezed.data(), reinterpret_cast<uint64_t*>(pixels + size_t(pitch) * y), Width);
    }
}

}  // namespace band
