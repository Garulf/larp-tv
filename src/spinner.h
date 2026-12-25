// The ring that turns in the middle of a black screen while a channel loads, like YouTube's: its arc grows from the
// front, shrinks from the back, and the whole turns all the while. No Windows or game code here (tests/spinner_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace spinner {

constexpr int kSize = 176;  // the square that holds the ring, in pixels
constexpr float kRadius = 72, kStroke = 14;
constexpr float kShortest = 0.03f, kStretch = 0.7f;  // in turns
constexpr uint64_t kStretchMs = 1400, kTurnMs = 1600;

struct Arc {
    float start, length;  // in turns, clockwise from the top
};

inline float eased(float part) { return part * part * (3 - 2 * part); }

inline Arc arcAt(uint64_t ms) {
    const float part = float(ms % kStretchMs) / kStretchMs;
    const float front = eased(std::min(part * 2, 1.0f)), back = eased(std::max(part * 2 - 1, 0.0f));
    const float stretches = std::fmod(float(ms / kStretchMs % 1000) * kStretch, 1.0f);
    const float start = float(ms % kTurnMs) / kTurnMs + stretches + back * kStretch;
    return {start - std::floor(start), kShortest + (front - back) * kStretch};
}

// How much of a pixel of the square the arc covers, from 0 to 255, with smooth edges and round ends.
inline uint8_t shade(const Arc& arc, int x, int y) {
    constexpr float kTurn = 2 * std::numbers::pi_v<float>;
    const float right = float(x) + 0.5f - kSize / 2.0f, down = float(y) + 0.5f - kSize / 2.0f;
    const float fromCentre = std::hypot(right, down);
    float away = std::abs(fromCentre - kRadius);
    if (away > kStroke / 2 + 1) return 0;
    float along = std::atan2(right, -down) / kTurn - arc.start;
    along -= std::floor(along);
    if (along > arc.length) {
        const auto fromEnd = [&](float turn) {
            return std::hypot(right - kRadius * std::sin(turn * kTurn), down + kRadius * std::cos(turn * kTurn));
        };
        away = std::min(fromEnd(arc.start), fromEnd(arc.start + arc.length));
    }
    return uint8_t(std::clamp(kStroke / 2 + 0.5f - away, 0.0f, 1.0f) * 255);
}

}  // namespace spinner
