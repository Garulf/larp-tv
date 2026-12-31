// Turns the ticks' sound into whatever the game's movie sound asks for, and says which tick is being heard.
// No Windows or game code here: tests/feed_test.cpp runs it on the build machine.
#pragma once
#include <algorithm>
#include <atomic>
#include <utility>
#include "ticks.h"

namespace ticks {

class Feed {
public:
    static constexpr size_t kStart = 4;  // ticks that must wait before the sound (re)starts
    static constexpr uint32_t kRemembered = kSampleRate / 2;  // frames that repeat() can give

    explicit Feed(Queue& queue) : queue_(queue), generation_(queue.generation()) {}

    // The next FRAMES of sound. Silence while there is nothing to play.
    void fill(int16_t* out, uint32_t frames, uint32_t rate, uint32_t channels, float gain) {
        std::lock_guard lock(mutex_);
        followRetune();
        const float from = std::exchange(gain_, gain), step = (gain - from) / float(std::max(frames, 1u));
        for (uint32_t i = 0; i < frames; ++i, ++written_, out += channels) {
            if (!has()) return silence(out, frames - i, channels);
            const float now = from + step * float(i);
            const int16_t* at = playing_->sound.data() + 2 * size_t(position_ / rate);
            if (channels == 1) out[0] = int16_t(float(at[0] + at[1]) / 2 * now);
            for (uint32_t c = 0; channels > 1 && c < channels; ++c) out[c] = c < 2 ? int16_t(float(at[c]) * now) : int16_t(0);
            given_[written_ % kRemembered] = {out[0], out[channels > 1]};
            position_ += kSampleRate;
            const uint64_t end = uint64_t(kSamples / 2) * rate;
            if (position_ >= end) {
                position_ -= end;
                playing_ = nullptr;
            }
        }
    }

    // The last FRAMES that fill() gave of this channel, again. Silence for what is longer ago.
    void repeat(int16_t* out, uint32_t frames, uint32_t channels) {
        std::lock_guard lock(mutex_);
        followRetune();
        std::fill(out, out + size_t(frames) * channels, int16_t(0));
        for (uint64_t ago = std::min<uint64_t>({frames, kRemembered, written_}); ago; --ago)
            for (uint32_t c = 0; c < std::min(channels, 2u); ++c) out[(frames - ago) * channels + c] = given_[(written_ - ago) % kRemembered][c];
    }

    uint32_t generation() const { return queue_.generation(); }

    // The tick that is heard while WAITING frames of what fill() gave are still to be played. Null before the first one.
    TickPtr heard(uint64_t waiting) {
        std::lock_guard lock(mutex_);
        followRetune();
        const uint64_t now = written_ > waiting ? written_ - waiting : 0;
        while (begun_.size() > 1 && begun_[1].at <= now) begun_.pop_front();
        return !begun_.empty() && begun_.front().at <= now ? begun_.front().tick : nullptr;
    }

    uint32_t gaps() const { return gaps_; }

private:
    using Frame = std::array<int16_t, 2>;
    struct Begun {
        uint64_t at;
        TickPtr tick;
    };

    void followRetune() {
        const uint32_t now = queue_.generation();
        if (now == generation_) return;
        generation_ = now;
        playing_ = nullptr;
        position_ = 0;
        running_ = false;
        begun_.clear();
        std::fill(given_.begin(), given_.end(), Frame{});
    }

    // Try the queue again on the next audio callback.
    void silence(int16_t* out, uint32_t frames, uint32_t channels) {
        std::fill_n(out, size_t(frames) * channels, int16_t(0));
        const size_t at = written_ % kRemembered, count = std::min(frames, kRemembered);
        const size_t first = std::min(count, kRemembered - at);
        std::fill_n(given_.begin() + at, first, Frame{});
        std::fill_n(given_.begin(), count - first, Frame{});
        written_ += frames;
    }

    bool has() {
        if (playing_) return true;
        if (!running_ && queue_.size() < kStart) return false;
        playing_ = queue_.pop();
        if (!playing_) {
            if (running_) ++gaps_;
            running_ = false;
            return false;
        }
        running_ = true;
        begun_.push_back({written_, playing_});
        return true;
    }

    Queue& queue_;
    std::mutex mutex_;
    uint32_t generation_;
    TickPtr playing_;
    uint64_t position_ = 0;  // in the tick, in 1/rate of its frames
    uint64_t written_ = 0;
    float gain_ = 1;
    bool running_ = false;
    std::deque<Begun> begun_;
    std::vector<Frame> given_ = std::vector<Frame>(kRemembered);
    std::atomic<uint32_t> gaps_{0};
};

// Plays a feed to nobody at its own speed, for a TV without sound. The sound gets kWait to begin first.
class Quiet {
public:
    static constexpr uint64_t kWait = 1500, kLongest = 100;  // ms

    void begin(uint64_t now) {
        until_ = now + kWait;
        plays_ = false;
    }
    bool plays() const { return plays_; }

    void play(Feed& feed, uint64_t now) {
        if (now <= until_) return;
        const uint64_t late = std::min(now - until_, kLongest);
        until_ = now;
        plays_ = true;
        std::array<int16_t, kSampleRate / 1000 * kLongest * 2> unheard;
        feed.fill(unheard.data(), uint32_t(late * kSampleRate / 1000), kSampleRate, 2, 0);
    }

private:
    uint64_t until_ = 0;
    bool plays_ = false;
};

}  // namespace ticks
