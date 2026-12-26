// A picture of ours on a screen in the game: two textures the game made for us, shown in turn on the screen's material.
#pragma once
#include <atomic>
#include <mutex>
#include "game.h"
#include "image.h"

struct Shown {
    uintptr_t image, view;
};

// A TV that the game plays a movie on is not drawn with the textures of its material. Each frame the game lends it the
// movie's picture; this lends ours instead. The phone in the player's hand gets its screen in the same way. The game never
// frees what is lent.
class MovieSwap {
public:
    enum Place { Tv, Phone, PlaceCount };

    static bool install(HMODULE module) {
        static constexpr uint8_t kStart[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48};
        return hookInstall(module, reinterpret_cast<void*>(game::at(0x423C20)), reinterpret_cast<void*>(onLend),
                           reinterpret_cast<void**>(&theirLend_), kStart, sizeof kStart);
    }
    static void show(uintptr_t entity, Shown shown, Place place) {
        uintptr_t borrower = 0;
        {
            const TableHeld held;
            borrower = borrowerOf(entity);
        }
        std::lock_guard lock(mutex_);
        borrowers_[place] = borrower;
        shown_[place] = shown;
    }
    static void stop(Place place) { borrowers_[place] = 0; }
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
        const auto place = borrower == borrowers_[Tv] ? Tv : borrower == borrowers_[Phone] ? Phone : PlaceCount;
        if (place == PlaceCount || !borrower) return;
        std::lock_guard lock(mutex_);
        auto& image = *reinterpret_cast<uintptr_t*>(borrower + kLentImage);
        if (!image) return;
        image = shown_[place].image;
        *reinterpret_cast<uintptr_t*>(borrower + kLentView) = shown_[place].view;
    }

    static inline void (*theirLend_)(uint64_t, uintptr_t);
    static inline std::mutex mutex_;
    static inline std::atomic<uintptr_t> borrowers_[PlaceCount] = {};
    static inline Shown shown_[PlaceCount];
};

class Picture {
public:
    Picture(uint16_t width, uint16_t height, image::Format format) : width_(width), height_(height), format_(format) {}

    bool create() {
        for (uintptr_t& image : images_) image = image::create(width_, height_, format_);
        game::log("textures %llx (view %llx), %llx (view %llx)%s", images_[0], view(0), images_[1], view(1), isMade() ? "" : ": FAILED");
        return isMade();
    }

    template <typename Draw>
    bool drawNext(Draw draw) {
        const int back = 1 - front_;
        if (!image::fill(images_[back], width_ * image::bytesPerPixel(format_), draw)) return false;
        front_ = back;
        return true;
    }

    bool isMade() const { return view(0) && view(1); }
    Shown shown() const { return {images_[front_], view(front_)}; }

private:
    uintptr_t view(int i) const { return image::viewOf(images_[i]); }

    const uint16_t width_, height_;
    const image::Format format_;
    uintptr_t images_[2] = {};
    int front_ = 0;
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

    bool isLit() const { return !isPlain() && MovieSwap::playsMovie(tv_.entity); }

    // True for a TV without the part that lights up. The game's own TVs have it, the ones that a plugin creates don't.
    bool isPlain() const {
        uint32_t id = 0, parts = 0;
        if (tv_.model != game::kSafehouseTv || !game::read(tv_.entity + 0x9C, id)) return false;
        const uintptr_t lights = reinterpret_cast<uintptr_t (*)(uint32_t)>(game::at(0x5162130))(id);
        return !lights || !game::read(lights + 0x3C, parts) || !parts;
    }

    void show(Shown shown) const {
        for (const Saved& s : saved_) set(s.slot, shown.view, 0);
        MovieSwap::show(tv_.entity, shown, MovieSwap::Tv);
    }

    void restore() const {
        for (const Saved& s : saved_) set(s.slot, s.view, s.streaming);
    }

    void detach() {
        MovieSwap::stop(MovieSwap::Tv);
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
