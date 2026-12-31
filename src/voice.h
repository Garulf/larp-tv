// Plays our sound as the sound of one of the game's movies. The game does the rest, as for its own channels:
// distance, direction, walls, rooms, the remote's volume and the player's sound settings.
//
// The game's video library (Bink) hands each movie's sound over in blocks, which the game keeps in a ring until its sound
// engine takes them. The blocks of the movie on the TV get our sound in place of the movie's. The picture follows what is
// heard, so what still waits in the ring and in the engine is counted. The engine likes to have 0.8 s waiting; as many
// pictures would have to wait too, so it gets less for our movie. It needs the full amount to begin with, so a movie that has
// not begun to sound is only silenced. On a TV that the game keeps mute nothing is ever heard, so there the clock takes over.
#pragma once
#include <atomic>
#include <mutex>
#include <utility>
#include "feed.h"
#include "game.h"
#include "ring.h"

namespace voice {

constexpr int kNoMovie = -1;
constexpr int kMostMovies = 8;  // that scripts can have open
constexpr uint32_t kMovieIds = 0xAB42E40, kFindMovie = 0x51B60, kBlockIsReady = 0xB99000, kEngineRoom = 0x43DB0D0;
constexpr size_t kPlayer = 0x08, kBink = 0x50, kLoops = 0x1C9;  // movie -> its player -> its Bink handle, and whether it starts again
// What Bink writes to: the number of channels, the rate, the ring, the Bink handle, the size of a block, the blocks.
constexpr size_t kOutRate = 0x34, kOutChannels = 0x38, kOutBink = 0x74, kOutBlockBytes = 0x98, kOutBlocks = 0xA4;
constexpr size_t kRingData = 0x00, kRingBytes = 0x0C, kRingLock = 0x10, kRingReaders = 0x38;
constexpr uint32_t kEnterLock = 0x4B40, kLeaveLock = 0x4D9DAB0;
// Which ring belongs to which Bink handle.
constexpr uint32_t kRings = 0x9DC6320;
constexpr size_t kRingsStride = 0x18, kRingsBink = 0x08, kRingsCount = 8;
// Where the engine takes the sound from: up to four places the movie is heard from, each with a ring. It can owe silence first.
constexpr size_t kEngine = 0x2A8, kEngineRings = kEngine + 0x128, kEngineStride = 0x40, kEnginePlaces = 4, kSilenceOwed = 0x3A0;
constexpr uint32_t kMostInEngine = ticks::kSampleRate / 4 * 2 * sizeof(int16_t);  // 0.25 s

inline uintptr_t find(int movie) {
    uint32_t id = 0;
    if (movie < 0 || movie >= kMostMovies || !game::read(game::at(kMovieIds) + 4 * movie, id) || !id) return 0;
    return reinterpret_cast<uintptr_t (*)(uint32_t)>(game::at(kFindMovie))(id);
}
inline uintptr_t binkOf(uintptr_t movie) {
    const uintptr_t player = movie ? game::pointerAt(movie + kPlayer) : 0;
    return player ? game::pointerAt(player + kBink) : 0;
}
inline uintptr_t ringOf(uintptr_t bink) {
    for (size_t i = 0; bink && i < kRingsCount; ++i)
        if (game::pointerAt(game::at(kRings) + kRingsStride * i + kRingsBink) == bink) return game::pointerAt(game::at(kRings) + kRingsStride * i);
    return 0;
}
inline uintptr_t engineRing(uintptr_t movie, size_t place) { return game::pointerAt(movie + kEngineRings + kEngineStride * place); }
inline ring::Reader readerOf(uintptr_t ring) {
    const uintptr_t readers = ring ? game::pointerAt(ring + kRingReaders) : 0;
    ring::Reader reader{};
    return readers && game::read(readers, reader) ? reader : ring::Reader{};
}
inline uint32_t waitingIn(uintptr_t ring) { return readerOf(ring).waiting; }

// One of the game's rings while nobody else writes or reads it.
class HeldRing {
public:
    explicit HeldRing(uintptr_t ring) : at_(ring) {
        if (!at_) return;
        reinterpret_cast<void (*)(uintptr_t)>(game::at(kEnterLock))(at_ + kRingLock);
        reader_ = reinterpret_cast<ring::Reader*>(game::pointerAt(at_ + kRingReaders));
        if (!game::read(at_ + kRingBytes, size_) || !size_ || !data()) reader_ = nullptr;
    }
    ~HeldRing() {
        if (at_) reinterpret_cast<void (*)(uintptr_t)>(game::at(kLeaveLock))(at_ + kRingLock);
    }
    HeldRing(const HeldRing&) = delete;

    void shorten(uint32_t most) {
        if (reader_) ring::shorten(*reader_, size_, most);
    }
    uint32_t waiting() const { return reader_ ? reader_->waiting : 0; }
    void replace(const uint8_t* from) {
        if (reader_) ring::replace(data(), *reader_, size_, from);
    }

private:
    uint8_t* data() const { return reinterpret_cast<uint8_t*>(game::pointerAt(at_ + kRingData)); }

    const uintptr_t at_;
    ring::Reader* reader_ = nullptr;
    uint32_t size_ = 0;
};

class Voice {
public:
    // False when the game's code is not as expected.
    static bool install(HMODULE module) {
        constexpr uint8_t kBlockStarts[] = {0x48, 0x83, 0xEC, 0x28, 0x45, 0x85, 0xC0, 0x74};
        constexpr uint8_t kRoomStarts[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28};
        scriptWait(0);
        if (!hookInstall(module, reinterpret_cast<void*>(game::at(kBlockIsReady)), reinterpret_cast<void*>(onBlock),
                         reinterpret_cast<void**>(&theirBlock_), kBlockStarts, sizeof kBlockStarts)) return false;
        scriptWait(0);
        return hookInstall(module, reinterpret_cast<void*>(game::at(kEngineRoom)), reinterpret_cast<void*>(onRoom),
                           reinterpret_cast<void**>(&theirRoom_), kRoomStarts, sizeof kRoomStarts);
    }

    // Plays FEED as the sound of MOVIE from now on; null ends it. To be called every frame.
    static void carry(ticks::Feed* feed, int movie) {
        std::lock_guard lock(mutex_);
        const uintptr_t at = feed ? find(movie) : 0;
        const uintptr_t bink = binkOf(at);
        if (at != at_ || bink != bink_) {
            if (at_ && find(movie_) == at_) {
                layOver(nullptr);  // what waits of ours is not heard any more
                loop(looped_);
            }
            feed_ = feed;
            movie_ = at ? movie : kNoMovie;
            at_ = at;
            bink_ = bink;
            sounds_ = false;
            places_ = {};
            quiet_.begin(GetTickCount64());
            if (at_) looped_ = loop(1);  // or the sound would stop at the end of the game's clip
            if (at_) layOver(nullptr);
        }
        if (!at_) return;
        const uint32_t generation = feed_->generation();
        const bool sounds = allPlacesSound();
        if (sounds && (!sounds_ || generation != generation_)) layOver(feed_);
        if (sounds != sounds_) quiet_.begin(GetTickCount64());
        sounds_ = sounds;
        generation_ = generation;
        if (!sounds_) quiet_.play(*feed_, GetTickCount64());
    }
    static void setVolume(float volume) { volume_ = volume; }

    // The tick to show now. It is heard when the picture has gone through the game's drawing, about one tick later.
    static ticks::TickPtr heard() {
        std::lock_guard lock(mutex_);
        if (find(movie_) != at_) return nullptr;
        if (!sounds_) return quiet_.plays() ? feed_->heard(0) : nullptr;
        uint32_t inEngine = 0, silence = 0;
        for (size_t i = 0; i < kEnginePlaces; ++i) inEngine = std::max(inEngine, waitingIn(engineRing(at_, i)));
        game::read(at_ + kSilenceOwed, silence);
        const uint64_t waiting = (uint64_t(waitingIn(ringOf(binkOf(at_)))) + silence + inEngine) / kFrameBytes;
        return feed_->heard(waiting - std::min<uint64_t>(waiting, ticks::kSamples / 2));
    }

private:
    template <typename T>
    static T field(const uint8_t* at, size_t offset) {
        T value;
        memcpy(&value, at + offset, sizeof value);
        return value;
    }

    // Runs on Bink's threads.
    static void onBlock(uint8_t* out, int block, uint32_t bytes) {
        fillBlock(out, block, bytes);
        theirBlock_(out, block, bytes);
    }

    static void fillBlock(uint8_t* out, int block, uint32_t bytes) {
        std::lock_guard lock(mutex_);
        if (!at_ || !bytes || find(movie_) != at_ || field<uintptr_t>(out, kOutBink) != binkOf(at_)) return;
        const uint32_t rate = field<uint32_t>(out, kOutRate), channels = field<uint32_t>(out, kOutChannels), size = field<uint32_t>(out, kOutBlockBytes);
        auto* blocks = field<uint8_t*>(out, kOutBlocks);
        if (!blocks || !rate || !channels || channels > 8 || bytes > size) return;
        if (!sounds_) return void(memset(blocks + size_t(block) * size, 0, bytes));
        feed_->fill(reinterpret_cast<int16_t*>(blocks + size_t(block) * size), uint32_t(bytes / (channels * sizeof(int16_t))), rate, channels, volume_);
    }

    // How many bytes of sound the engine still takes.
    static int onRoom(uintptr_t engine) {
        const int room = theirRoom_(engine);
        std::lock_guard lock(mutex_);
        if (!sounds_ || engine != at_ + kEngine) return room;
        uint32_t waiting = 0;
        for (size_t i = 0; i < kEnginePlaces; ++i) waiting = std::max(waiting, waitingIn(engineRing(at_, i)));
        return std::min(room, int(kMostInEngine - std::min(waiting, kMostInEngine)));
    }

    // Whether the engine has begun to read at every place the movie is heard from.
    static bool allPlacesSound() {
        bool any = false, all = true;
        for (size_t i = 0; i < kEnginePlaces; ++i) {
            Place& place = places_[i];
            const uintptr_t ring = engineRing(at_, i);
            const uint32_t reads = readerOf(ring).reads;
            if (ring != place.ring) place = {ring, reads, false};
            place.sounds = place.sounds || reads != place.began;
            any = any || ring;
            all = all && (!ring || place.sounds);
        }
        return any && all;
    }

    // Says what it was before.
    static uint8_t loop(uint8_t loops) {
        const uintptr_t player = game::pointerAt(at_ + kPlayer);
        return player ? std::exchange(*reinterpret_cast<uint8_t*>(player + kLoops), loops) : 0;
    }

    // Puts the last that FEED gave over everything of the movie that waits, so that the sound goes on when the movie changes
    // and stops when the channel does. Without FEED it is silence.
    static void layOver(ticks::Feed* feed) {
        HeldRing out(ringOf(binkOf(at_)));
        const uint32_t newest = out.waiting();
        std::vector<uint8_t> sound(newest);
        for (size_t i = 0; i < kEnginePlaces; ++i) {
            HeldRing engine(engineRing(at_, i));
            if (feed) engine.shorten(kMostInEngine);
            sound.assign(engine.waiting() + newest, 0);
            if (feed) feed->repeat(reinterpret_cast<int16_t*>(sound.data()), uint32_t(sound.size() / kFrameBytes), kFrameBytes / sizeof(int16_t));
            engine.replace(sound.data());
        }
        out.replace(sound.data() + sound.size() - newest);
    }

    struct Place {
        uintptr_t ring;
        uint32_t began;  // where the engine would read first
        bool sounds;
    };

    static constexpr uint32_t kFrameBytes = 2 * sizeof(int16_t);  // the game's movies are all stereo
    static inline void (*theirBlock_)(uint8_t*, int, uint32_t);
    static inline int (*theirRoom_)(uintptr_t);
    static inline std::mutex mutex_;
    static inline ticks::Feed* feed_ = nullptr;
    static inline int movie_ = kNoMovie;
    static inline uintptr_t at_ = 0, bink_ = 0;  // where that movie is, and its Bink handle
    static inline uint32_t generation_ = 0;
    static inline std::array<Place, kEnginePlaces> places_{};
    static inline bool sounds_ = false;
    static inline ticks::Quiet quiet_;
    static inline uint8_t looped_ = 0;
    static inline std::atomic<float> volume_{0};
};

}  // namespace voice
