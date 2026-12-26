// A movie of our own for a TV that plays none. The game then draws the TV as switched on, with light of its own and the whole
// picture on the screen; the material of a dark screen shows only a part of a picture. Nobody sees the movie: screen.h puts our
// picture in its place, and voice.h loops it and gives it its sound.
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

    bool isOnTv() const { return plays_; }

    void close() {
        if (plays_) putOnTv(voice::kNoMovie);
        giveWay();
    }

    // Closes the movie when the game has put one of its own on the TV.
    void giveWay() {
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
    static constexpr uint32_t kPutOnEntity = 0x13EB730;  // what VI_SET_BINK_MOVIE_ON_ENTITY calls: the entity, its screen, the movie
    static constexpr uint32_t kSwitch = 0x20835D0;  // what native B89B3E498232E254 calls: the entity, on or off
    static constexpr int kLikeATv = 0x5D79562;
    static constexpr uint64_t kRetryMs = 1000;

    struct ScriptLock {
        ScriptLock() { use(voice::kEnterLock); }
        ~ScriptLock() { use(voice::kLeaveLock); }
        ScriptLock(const ScriptLock&) = delete;
        ScriptLock& operator=(const ScriptLock&) = delete;

    private:
        static void use(uint32_t function) { reinterpret_cast<void (*)(uintptr_t)>(game::at(function))(game::at(kScriptLock)); }
    };

    void putOnTv(int movie) const {
        game::Object tv;
        if (!game::describe(entity_, tv)) return;
        const ScriptLock lock;
        reinterpret_cast<bool (*)(uintptr_t, int, int)>(game::at(kPutOnEntity))(entity_, 0, movie);
        reinterpret_cast<void (*)(uintptr_t, bool)>(game::at(kSwitch))(entity_, movie != voice::kNoMovie);
    }

    void start() {
        vh::invoke<void>(kOnTheHud, movie_, FALSE);
        vh::invoke<void>(kPlay, movie_);
        {
            const ScriptLock lock;
            reinterpret_cast<void (*)(int, uintptr_t, int)>(game::at(kHeardFrom))(movie_, entity_, kLikeATv);
        }
        putOnTv(movie_);
        vh::invoke<void>(kVolume, movie_, 1.0f);
        plays_ = true;
    }

    int movie_ = voice::kNoMovie;
    bool plays_ = false;
    uintptr_t entity_ = 0;
    uint64_t nextTry_ = 0;
};
