// A picture of ours on a TV: two textures the game made for us, shown in turn on the TV's screen material.
#pragma once
#include "game.h"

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
    uintptr_t shown() const { return view(front_); }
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

    void show(uintptr_t view) const {
        for (const Saved& s : saved_) set(s.slot, view, 0);
    }

    void restore() const {
        for (const Saved& s : saved_) set(s.slot, s.view, s.streaming);
    }

    void detach() {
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
