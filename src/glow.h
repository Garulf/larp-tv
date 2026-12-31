// The game lights a TV's screen like any other surface, so a plain picture is nearly black in a dark room. Pictures go
// to it as half floats instead, where white can be brighter than 1. No Windows or game code here (tests/ticks_test.cpp).
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

class Glow {
public:
    static constexpr int kLeast = 1, kMost = 8;

    explicit Glow(float brightness) {
        for (int i = 0; i < 256; ++i) {
            const float value = float(i) / 255;
            const float light = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
            const uint64_t half = toHalf(light * brightness);
            red_[i] = half | uint64_t(0x3C00) << 48;
            green_[i] = half << 16;
            blue_[i] = half << 32;
        }
    }

    // RGBA bytes to half floats, COUNT pixels.
    void light(const uint8_t* rgba, uint64_t* out, size_t count) const {
        for (size_t i = 0; i < count; ++i, rgba += 4) out[i] = pixel(rgba[0], rgba[1], rgba[2]);
    }
    uint64_t pixel(uint8_t r, uint8_t g, uint8_t b) const {
        return red_[r] | green_[g] | blue_[b];
    }

    // Zero or a value from 2^-14 up to 65504; what is smaller becomes zero.
    static uint16_t toHalf(float value) {
        const uint32_t bits = std::bit_cast<uint32_t>(value);
        const int exponent = int(bits >> 23) - 127 + 15;
        if (exponent <= 0) return 0;
        return uint16_t((uint32_t(exponent) << 10 | (bits >> 13 & 0x3FF)) + (bits >> 12 & 1));
    }

private:
    std::array<uint64_t, 256> red_, green_, blue_;
};
