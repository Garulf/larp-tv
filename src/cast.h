// The video that the phone has cast to the TV: how far it is, and when the helper has to be told to play it from there.
// No Windows or game code here (tests/cast_test.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include "ticks.h"

namespace cast {

struct Video {
    std::string channel, url, title;
    int seconds = 0;
};

class Cast {
public:
    static constexpr int kJump = 10;
    static constexpr double kTail = 3;  // a jump ends this long before the video does, so that there is something to see
    static constexpr uint64_t kSettledMs = 350;  // several jumps in a row become one

    bool isOn() const { return on_; }
    bool isPaused() const { return paused_; }
    bool isLoading() const { return loading_; }
    double position() const { return position_; }
    const Video& video() const { return video_; }

    void begin(Video video, uint64_t now) {
        *this = {};
        video_ = std::move(video);
        on_ = true;
        playAt(now);
    }
    void end() { *this = {}; }

    // The tick with this number, counted from where it was last told to play, is on the TV.
    void show(uint32_t number) {
        if (paused_ || due_) return;
        position_ = from_ + double(number) / ticks::kFramesPerSecond;
        loading_ = false;
    }

    void pauseOrPlay(uint64_t now) {
        paused_ = !paused_;
        if (!paused_) return playAt(now);
        due_.reset();
        loading_ = false;
    }

    void jump(int seconds, uint64_t now) {
        position_ = std::clamp(position_ + seconds, 0.0, std::max(0.0, video_.seconds - kTail));
        if (!paused_) playAt(now + kSettledMs);
    }

    // From how far on to play, once each time that this has changed.
    std::optional<double> takeStart(uint64_t now) {
        if (!due_ || now < *due_) return {};
        due_.reset();
        return from_ = position_;
    }

private:
    void playAt(uint64_t when) {
        due_ = when;
        loading_ = true;
    }

    Video video_;
    bool on_ = false, paused_ = false, loading_ = false;
    double from_ = 0, position_ = 0;
    std::optional<uint64_t> due_;
};

}  // namespace cast
