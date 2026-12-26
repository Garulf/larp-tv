// The video that the phone has cast to the TV: how far it is, and when the helper has to be told to play it from there.
// No Windows or game code here (tests/cast_test.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "ticks.h"

namespace cast {

struct Video {
    std::string channel, url, title, by;  // the channel's address, and the name of whoever made it
    int seconds = 0;  // 0 while that is not known, and for what is live
};

// What the app on a real phone wants, as the helper passes it on.
struct Command {
    enum class Kind { None, Play, Pause, Resume, Seek, Stop, Volume, About } kind = Kind::None;
    std::string video, title, by;
    int number = 0;  // seconds or percent
};

inline Command parseCommand(const std::string& text) {
    std::vector<std::string> words;
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find('\t', at), text.size());
        words.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    words.resize(5);
    using Kind = Command::Kind;
    const std::string& what = words[0];
    if (what == "play") return {Kind::Play, words[1], "", "", std::atoi(words[2].c_str())};
    if (what == "about") return {Kind::About, words[1], words[4], words[3], std::atoi(words[2].c_str())};
    if (what == "seek") return {Kind::Seek, "", "", "", std::atoi(words[1].c_str())};
    if (what == "volume") return {Kind::Volume, "", "", "", std::atoi(words[1].c_str())};
    return {what == "pause" ? Kind::Pause : what == "resume" ? Kind::Resume : what == "stop" ? Kind::Stop : Kind::None, "", "", "", 0};
}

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

    void begin(Video video, uint64_t now, double seconds = 0) {
        *this = {};
        video_ = std::move(video);
        position_ = seconds;
        on_ = true;
        playAt(now);
    }
    void end() { *this = {}; }

    void learn(const std::string& title, const std::string& by, int seconds) {
        video_.title = title;
        video_.by = by;
        video_.seconds = seconds;
    }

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

    void jump(int seconds, uint64_t now) { goTo(position_ + seconds, now); }
    void goTo(double seconds, uint64_t now) {
        position_ = std::max(0.0, video_.seconds ? std::min(seconds, video_.seconds - kTail) : seconds);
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
