// What the helper sends, and the short queue of ticks between the network, the sound and the picture.
// No Windows or game code here: tests/ticks_test.cpp runs it on the build machine.
#pragma once
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ticks {

constexpr uint32_t kWidth = 1280, kHeight = 720, kFramesPerSecond = 30, kSampleRate = 48000;
constexpr size_t kPictureBytes = size_t(kWidth) * kHeight * 4;
constexpr size_t kSamples = kSampleRate / kFramesPerSecond * 2;
constexpr size_t kSoundBytes = kSamples * sizeof(int16_t);
constexpr uint32_t kMaxText = 1 << 20;

struct Tick {
    uint32_t generation = 0, number = 0;  // the number counts from 0 in each generation
    std::array<int16_t, kSamples> sound;
    std::vector<uint8_t> picture = std::vector<uint8_t>(kPictureBytes);
};
using TickPtr = std::shared_ptr<Tick>;

// Holds a fixed number of ticks. A tick from pop() comes back by itself when its last user lets go of it.
class Queue {
public:
    explicit Queue(size_t count) { shared_->free.resize(count); }

    // Starts a new generation: what is queued is dropped, and so is what still arrives of older ones.
    void retune(uint32_t generation) {
        std::lock_guard lock(shared_->mutex);
        shared_->generation = generation;
        shared_->pushed = 0;
        for (auto& tick : shared_->ready) shared_->free.push_back(std::move(tick));
        shared_->ready.clear();
        shared_->changed.notify_all();
    }

    // A tick to fill, or null once GENERATION is not the current one or the queue is closed. Waits for a free one.
    std::unique_ptr<Tick> empty(uint32_t generation) {
        std::unique_lock lock(shared_->mutex);
        const auto over = [&] { return shared_->closed || shared_->generation != generation; };
        shared_->changed.wait(lock, [&] { return over() || !shared_->free.empty(); });
        if (over()) return nullptr;
        auto tick = std::move(shared_->free.back());
        shared_->free.pop_back();
        lock.unlock();
        // The receiver allocates each picture on first use, outside the sound thread's lock.
        if (!tick) tick = std::make_unique<Tick>();
        tick->generation = generation;
        return tick;
    }

    void push(std::unique_ptr<Tick> tick) {
        std::lock_guard lock(shared_->mutex);
        if (tick->generation != shared_->generation) return shared_->giveBack(std::move(tick));
        tick->number = shared_->pushed++;
        shared_->ready.push_back(std::move(tick));
    }

    void giveBack(std::unique_ptr<Tick> tick) {
        std::lock_guard lock(shared_->mutex);
        shared_->giveBack(std::move(tick));
    }

    TickPtr pop() {
        std::lock_guard lock(shared_->mutex);
        if (shared_->ready.empty()) return nullptr;
        Tick* tick = shared_->ready.front().release();
        shared_->ready.pop_front();
        return TickPtr(tick, [shared = shared_](Tick* used) {
            std::lock_guard lock(shared->mutex);
            shared->giveBack(std::unique_ptr<Tick>(used));
        });
    }

    size_t size() const {
        std::lock_guard lock(shared_->mutex);
        return shared_->ready.size();
    }
    uint32_t generation() const {
        std::lock_guard lock(shared_->mutex);
        return shared_->generation;
    }
    void close() {
        std::lock_guard lock(shared_->mutex);
        shared_->closed = true;
        shared_->changed.notify_all();
    }

private:
    struct Shared {
        std::mutex mutex;
        std::condition_variable changed;
        std::vector<std::unique_ptr<Tick>> free;
        std::deque<std::unique_ptr<Tick>> ready;
        uint32_t generation = 0, pushed = 0;
        bool closed = false;

        void giveBack(std::unique_ptr<Tick> tick) {
            free.push_back(std::move(tick));
            changed.notify_all();
        }
    };
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
};

struct Header {
    char kind[4];
    uint32_t generation, length;
};
static_assert(sizeof(Header) == 12);

// Reads one message. READ fills a buffer or returns false when the connection is gone; TEXT gets the lists and
// status lines. False ends the connection.
template <typename Read, typename Text>
bool receive(Queue& queue, Read read, Text text) {
    Header header;
    if (!read(&header, sizeof header)) return false;
    if (header.kind[0] != 'T') {
        if (header.length > kMaxText) return false;
        std::string content(header.length, '\0');
        if (!read(content.data(), content.size())) return false;
        text(header.kind[0], header.generation, std::move(content));
        return true;
    }
    if (header.length != kSoundBytes + kPictureBytes) return false;
    if (auto tick = queue.empty(header.generation)) {
        const bool whole = read(tick->sound.data(), kSoundBytes) && read(tick->picture.data(), kPictureBytes);
        if (whole) queue.push(std::move(tick));
        else queue.giveBack(std::move(tick));
        return whole;
    }
    uint8_t ignored[16384];
    for (size_t left = header.length; left;) {
        const size_t part = left < sizeof ignored ? left : sizeof ignored;
        if (!read(ignored, part)) return false;
        left -= part;
    }
    return true;
}

struct Channel {
    std::string url, name;

    // The TVs have these channels. YouTube's are on the phone, to cast from.
    bool isForTv() const { return url.starts_with("plex "); }
};

inline std::vector<Channel> only(bool forTv, std::vector<Channel> channels) {
    std::erase_if(channels, [&](const Channel& channel) { return channel.isForTv() != forTv; });
    return channels;
}

inline std::vector<Channel> parseChannels(const std::string& text) {
    std::vector<Channel> channels;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const size_t tab = text.find('\t', at);
        if (tab != std::string::npos && tab < end) channels.push_back({text.substr(at, tab - at), text.substr(tab + 1, end - tab - 1)});
        at = end + 1;
    }
    return channels;
}

}  // namespace ticks
