// A movie of our own for a TV that plays none: nobody sees it, and voice.h loops it and gives it its sound.
// Opened, started and heard from the TV the way the game's TV script does it.
#pragma once
#include "voice.h"

class Carrier {
public:
    ~Carrier() { close(); }

    // The movie to play the sound with, heard from the TV ENTITY. voice::kNoMovie until the game has loaded it.
    int movieFor(uintptr_t entity) {
        if (movie_ != voice::kNoMovie && (entity != entity_ || !voice::find(movie_))) close();
        if (movie_ == voice::kNoMovie) {
            if (GetTickCount64() < nextTry_) return voice::kNoMovie;
            nextTry_ = GetTickCount64() + kRetryMs;
            movie_ = vh::invoke<int>(kOpen, kName, TRUE, FALSE, FALSE, FALSE, 0.0f);
            entity_ = entity;
        }
        if (!plays_ && movie_ != voice::kNoMovie && vh::invoke<int>(kState, movie_) == kReady) start();
        return plays_ ? movie_ : voice::kNoMovie;
    }

    void close() {
        if (movie_ != voice::kNoMovie && voice::find(movie_)) {
            vh::invoke<void>(kHeardFromNothing, movie_);
            vh::invoke<void>(kRelease, movie_);
        }
        movie_ = voice::kNoMovie;
        plays_ = false;
    }

private:
    static constexpr uint64_t kOpen = 0x41A3B779106F0024ull, kState = 0x0435B9DE747F9CE2ull, kOnTheHud = 0xAC491CAF5FD9421Cull,
                              kPlay = 0xA5016779EEC949E3ull, kVolume = 0x1EB7555E83290BD6ull, kHeardFromNothing = 0x2A7CF556B27DD496ull,
                              kRelease = 0x1F33DC2C833FD48Bull;
    static constexpr uint32_t kName = 0x4A6036A8;  // one of the clips on the game's first channel
    static constexpr int kReady = 2;
    static constexpr uint32_t kHeardFrom = 0x15A0850, kScriptLock = 0xAAD44E0;  // what native 48A2E72C85A0662A calls, and its lock
    static constexpr int kLikeATv = 0x5D79562;
    static constexpr uint64_t kRetryMs = 1000;

    void start() {
        vh::invoke<void>(kOnTheHud, movie_, FALSE);
        vh::invoke<void>(kPlay, movie_);
        const uintptr_t lock = game::at(kScriptLock);
        reinterpret_cast<void (*)(uintptr_t)>(game::at(voice::kEnterLock))(lock);
        reinterpret_cast<void (*)(int, uintptr_t, int)>(game::at(kHeardFrom))(movie_, entity_, kLikeATv);
        reinterpret_cast<void (*)(uintptr_t)>(game::at(voice::kLeaveLock))(lock);
        vh::invoke<void>(kVolume, movie_, 1.0f);
        plays_ = true;
    }

    int movie_ = voice::kNoMovie;
    bool plays_ = false;
    uintptr_t entity_ = 0;
    uint64_t nextTry_ = 0;
};
