// A picture of ours on a TV: two textures the game made for us, shown in turn on the TV's screen material.
#pragma once
#include <atomic>
#include <mutex>
#include "game.h"

struct Shown {
    uintptr_t image, view;
};

// A TV that the game plays a movie on is not drawn with the textures of its material. Each frame the game lends it the
// movie's picture; for one TV, this lends ours instead. The game never frees what is lent.
class MovieSwap {
public:
    static bool install(HMODULE module) {
        static constexpr uint8_t kStart[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48};
        return hookInstall(module, reinterpret_cast<void*>(game::at(0x423C20)), reinterpret_cast<void*>(onLend),
                           reinterpret_cast<void**>(&theirLend_), kStart, sizeof kStart);
    }
    static void show(uintptr_t entity, Shown shown) {
        uintptr_t borrower = 0;
        {
            const TableHeld held;
            borrower = borrowerOf(entity);
        }
        std::lock_guard lock(mutex_);
        borrower_ = borrower;
        shown_ = shown;
    }
    static void stop() { borrower_ = 0; }
    static bool playsMovie(uintptr_t entity) {
        const TableHeld held;
        const uintptr_t borrower = borrowerOf(entity);
        uint8_t flags = 0;
        return borrower && game::read(borrower + kFlags, flags) && (flags & kLent);
    }

private:
    static constexpr size_t kLentImage = 0x40, kLentView = 0x50, kFlags = 0x6D;
    static constexpr uint8_t kLent = 0x40;

    // The game's own lock on its table of borrowers. A thread that has it can take it again.
    struct TableHeld {
        TableHeld() { use(0x4B40); }
        ~TableHeld() { use(0x4D9DAB0); }
        TableHeld(const TableHeld&) = delete;
        TableHeld& operator=(const TableHeld&) = delete;

    private:
        static void use(uint32_t function) { reinterpret_cast<void (*)(uintptr_t)>(game::at(function))(game::at(0x7663CC0)); }
    };

    static uintptr_t borrowerOf(uintptr_t entity) {
        return reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(game::at(0x54868D0))(entity, 0);
    }

    static void onLend(uint64_t key, uintptr_t borrower) {
        theirLend_(key, borrower);
        if (borrower != borrower_) return;
        std::lock_guard lock(mutex_);
        auto& image = *reinterpret_cast<uintptr_t*>(borrower + kLentImage);
        if (!image) return;
        image = shown_.image;
        *reinterpret_cast<uintptr_t*>(borrower + kLentView) = shown_.view;
    }

    static inline void (*theirLend_)(uint64_t, uintptr_t);
    static inline std::mutex mutex_;
    static inline std::atomic<uintptr_t> borrower_ = 0;
    static inline Shown shown_;
};

class Picture {
public:
    static constexpr uint32_t kWidth = 1280, kHeight = 720, kPixelBytes = 8;

    bool create() {
        uint8_t desc[14] = {}, zero[16] = {};
        using Init = bool (*)(uint8_t*, uint8_t, uint16_t, uint16_t, uint8_t, uint8_t, uint8_t, uint16_t, uint8_t);
        using Make = uintptr_t (*)(uint64_t, const uint8_t*, int, int, const uint8_t*, uint32_t, uint8_t,
                                   const uint8_t*, const int*, uint8_t*);
        game::function<Init>(game::DescInit)(desc, 0, 0, 0, 1, 0, 255, 1, 1);
        const uint16_t width = kWidth, height = kHeight;
        memcpy(desc, &width, 2);
        memcpy(desc + 2, &height, 2);
        desc[7] = 0x0A;  // R16G16B16A16_FLOAT, see glow.h
        desc[8] = 0;
        for (uintptr_t& image : images_)
            image = game::function<Make>(game::Create)(0, desc, 2, 2, nullptr, 0x108, 1, zero, nullptr, nullptr);
        const bool ok = view(0) && view(1);
        game::log("textures %llx (view %llx), %llx (view %llx)%s", images_[0], view(0), images_[1], view(1),
                  ok ? "" : ": FAILED");
        return ok;
    }

    template <typename Draw>
    bool drawNext(Draw draw) {
        const int back = 1 - front_;
        game::MapContext map;
        map.image = images_[back];
        if (!game::function<bool (*)(game::MapContext*)>(game::Map)(&map)) return false;
        const bool ok = map.pixels && map.rowPitch >= kWidth * kPixelBytes;
        if (ok) draw(map.pixels, map.rowPitch);
        game::function<void (*)(game::MapContext*)>(game::Unmap)(&map);
        pitch_ = map.rowPitch;
        if (ok) front_ = back;
        return ok;
    }

    void release() {
        for (uintptr_t& image : images_) {
            if (game::plausible(image)) game::function<void (*)(uintptr_t)>(game::Release)(image);
            image = 0;
        }
    }

    bool isMade() const { return view(0) && view(1); }
    Shown shown() const { return {images_[front_], view(front_)}; }
    uint32_t pitch() const { return pitch_; }

private:
    uintptr_t view(int i) const { return game::plausible(images_[i]) ? game::pointerAt(images_[i] + 0x28) : 0; }

    uintptr_t images_[2] = {};
    int front_ = 0;
    uint32_t pitch_ = 0;
};

class Screen {
public:
    bool attach(const game::Object& tv, size_t material = game::kScreenShader) {
        tv_ = tv;
        group_ = game::shaderGroupOf(tv.entity);
        const auto shaders = group_ ? game::shadersOf(group_) : std::vector<uintptr_t>{};
        game::log("TV %llx: %zu materials", tv.model, shaders.size());
        if (shaders.size() <= material) return false;
        shader_ = shaders[material];
        const uintptr_t data = shader_ ? game::pointerAt(shader_ + 0x10) : 0;
        if (!data) return false;
        for (uint32_t sampler : game::kScreenSamplers) {
            uint16_t slot = 0;
            uint64_t raw = 0;
            if (!game::samplerSlot(shader_, sampler, slot) || has(slot) || !game::read(data + 8 * slot, raw)) continue;
            Saved saved{slot, 0, 0};
            if (raw >> 63) saved.streaming = raw & 0x7FFFFFFFFFFFFFFFull;
            if (!game::plausible(saved.streaming)) saved.streaming = 0;
            if (saved.streaming)
                game::function<void (*)(uintptr_t, uint32_t)>(game::AddRef)(saved.streaming, game::kStreamingRefFlag);
            saved.view = game::function<uintptr_t (*)(uintptr_t, uint16_t)>(game::GetView)(data, slot);
            game::log("screen sampler %08x: slot %u, was view %llx, streamed %llx", sampler, slot, saved.view, saved.streaming);
            saved_.push_back(saved);
        }
        return !saved_.empty();
    }

    // The TV can stream out at any time; its material must not be touched after that.
    bool alive() const {
        game::Object now;
        return group_ && game::describe(tv_.entity, now) && now.model == tv_.model &&
               game::distance(now.position, tv_.position) < 0.5f && game::shaderGroupOf(tv_.entity) == group_;
    }

    bool isLit() const { return MovieSwap::playsMovie(tv_.entity); }

    void show(Shown shown) const {
        for (const Saved& s : saved_) set(s.slot, shown.view, 0);
        MovieSwap::show(tv_.entity, shown);
    }

    void restore() const {
        for (const Saved& s : saved_) set(s.slot, s.view, s.streaming);
    }

    void detach() {
        MovieSwap::stop();
        if (alive()) restore();
        for (const Saved& s : saved_)
            if (s.streaming)
                game::function<void (*)(uintptr_t, uint32_t)>(game::ReleaseRef)(s.streaming, game::kStreamingRefFlag);
        saved_.clear();
        group_ = 0;
    }

private:
    struct Saved {
        uint16_t slot;
        uintptr_t view, streaming;
    };

    bool has(uint16_t slot) const {
        for (const Saved& s : saved_)
            if (s.slot == slot) return true;
        return false;
    }
    void set(uint16_t slot, uintptr_t view, uintptr_t streaming) const {
        game::function<void (*)(uintptr_t, uint16_t, uint8_t, uintptr_t, uintptr_t)>(game::SetTexture)(shader_, slot, 0, view, streaming);
    }

    game::Object tv_;
    uintptr_t group_ = 0, shader_ = 0;
    std::vector<Saved> saved_;
};
