// Plays the ticks' sound, and says which tick is being heard: the picture follows the sound.
#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include "ticks.h"

class Speaker {
public:
    explicit Speaker(ticks::Queue& queue) : queue_(queue), thread_([this] { run(); }) {}
    ~Speaker() {
        ending_ = true;
        thread_.join();
    }
    Speaker(const Speaker&) = delete;
    Speaker& operator=(const Speaker&) = delete;

    void setVolume(float volume) { volume_ = volume; }
    // Called each script tick. Without it (pause menu, loading) the sound stops and the channel waits.
    void gameIsRunning() { lastSeen_ = GetTickCount64(); }
    ticks::TickPtr heard() const {
        std::lock_guard lock(mutex_);
        return heard_;
    }
    bool hasDevice() const { return hasDevice_; }
    uint32_t gaps() const { return gaps_; }

private:
    static constexpr size_t kAhead = 4;   // ticks given to Windows, 133 ms
    static constexpr size_t kStart = 4;   // ticks that must wait before the sound (re)starts
    static constexpr uint64_t kPausedMs = 500;

    struct Playing {
        ticks::TickPtr tick;
        WAVEHDR header{};
        std::array<int16_t, ticks::kSamples> samples;
        std::chrono::steady_clock::time_point ends;
    };

    void run() {
        const HANDLE turned = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, ticks::kSampleRate, ticks::kSampleRate * 4, 4, 16, 0};
        hasDevice_ = waveOutOpen(&device_, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(turned), 0, CALLBACK_EVENT) == MMSYSERR_NOERROR;
        std::deque<std::unique_ptr<Playing>> playing;
        uint32_t generation = queue_.generation();
        while (!ending_) {
            if (const uint32_t now = queue_.generation(); now != generation) {
                generation = now;
                silence(playing);
                publish(nullptr);
            }
            while (!playing.empty() && isOver(*playing.front())) finish(playing);
            const bool paused = GetTickCount64() - lastSeen_ > kPausedMs;
            const bool started = !playing.empty() || queue_.size() >= kStart;
            while (!paused && started && playing.size() < kAhead) {
                auto tick = queue_.pop();
                if (!tick) break;
                start(playing, std::move(tick));
            }
            if (!playing.empty()) publish(playing.front()->tick);
            WaitForSingleObject(turned, 5);
        }
        silence(playing);
        publish(nullptr);
        if (hasDevice_) waveOutClose(device_);
        CloseHandle(turned);
    }

    void start(std::deque<std::unique_ptr<Playing>>& playing, ticks::TickPtr tick) {
        auto next = std::make_unique<Playing>();
        const float target = volume_;
        for (size_t i = 0; i < ticks::kSamples; ++i) {
            const float gain = gain_ + (target - gain_) * float(i) / ticks::kSamples;
            next->samples[i] = int16_t(tick->sound[i] * gain);
        }
        gain_ = target;
        next->tick = std::move(tick);
        if (hasDevice_) {
            next->header.lpData = reinterpret_cast<LPSTR>(next->samples.data());
            next->header.dwBufferLength = ticks::kSoundBytes;
            waveOutPrepareHeader(device_, &next->header, sizeof next->header);
            if (waveOutWrite(device_, &next->header, sizeof next->header) != MMSYSERR_NOERROR) next->header.dwFlags |= WHDR_DONE;
        } else {
            const auto now = std::chrono::steady_clock::now();
            const auto begins = playing.empty() ? now : playing.back()->ends;
            next->ends = begins + std::chrono::microseconds(1000000 / ticks::kFramesPerSecond);
        }
        playing.push_back(std::move(next));
    }

    bool isOver(const Playing& one) const {
        return hasDevice_ ? one.header.dwFlags & WHDR_DONE : std::chrono::steady_clock::now() >= one.ends;
    }

    void finish(std::deque<std::unique_ptr<Playing>>& playing) {
        if (hasDevice_) waveOutUnprepareHeader(device_, &playing.front()->header, sizeof(WAVEHDR));
        playing.pop_front();
        if (playing.empty()) ++gaps_;
    }

    void silence(std::deque<std::unique_ptr<Playing>>& playing) {
        if (hasDevice_) waveOutReset(device_);
        while (!playing.empty()) finish(playing);
    }

    void publish(ticks::TickPtr tick) {
        std::lock_guard lock(mutex_);
        heard_.swap(tick);
    }

    ticks::Queue& queue_;
    HWAVEOUT device_ = nullptr;
    float gain_ = 0;
    mutable std::mutex mutex_;
    ticks::TickPtr heard_;
    std::atomic<float> volume_{0};
    std::atomic<uint64_t> lastSeen_{0};
    std::atomic<uint32_t> gaps_{0};
    std::atomic<bool> hasDevice_{false}, ending_{false};
    std::thread thread_;
};
