// Our icon on the phone. The game draws an icon from its own store of pictures, by its key; for one that no app of the
// game uses, this gives it our texture instead at the moment it makes the picture to draw. The store itself stays as it is.
#pragma once
#include <atomic>
#include "icon.h"
#include "image.h"

class PhoneIcon {
public:
    static constexpr uint64_t kKey = 0x7F76BAFA77B67264ull;  // APP_ICON_DEFAULT, a grey square

    // False when the game's code is not as expected; the tile is a grey square then.
    static bool install(HMODULE module) {
        constexpr uint8_t kKeyedStarts[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xCE};
        constexpr uint8_t kPlainStarts[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48};
        uint8_t plain[sizeof kPlainStarts] = {};
        if (!game::read(game::at(kPlain), plain) || memcmp(plain, kPlainStarts, sizeof plain)) return false;
        const uintptr_t made = image::create(icon::kSize, icon::kSize, image::Colour8);
        if (!image::viewOf(made) || !image::fill(made, icon::kSize * 4, draw)) return false;
        texture_ = made;  // for as long as the game runs: a picture on the screen may still use it
        return hookInstall(module, reinterpret_cast<void*>(game::at(kKeyed)), reinterpret_cast<void*>(onKeyed),
                           reinterpret_cast<void**>(&theirKeyed_), kKeyedStarts, sizeof kKeyedStarts);
    }

private:
    static constexpr uint32_t kKeyed = 0x40370F0, kPlain = 0x1767B70;
    using Keyed = uintptr_t (*)(uintptr_t maker, uintptr_t texture, uint64_t key, const uint32_t* size, uint32_t flags);
    using Plain = uintptr_t (*)(uintptr_t maker, uintptr_t texture, uint32_t fallback, const uint32_t* size, uint32_t flags);

    static void draw(uint8_t* pixels, uint32_t pitch) {
        for (int y = 0; y < icon::kSize; ++y)
            for (int x = 0; x < icon::kSize; ++x) reinterpret_cast<uint32_t*>(pixels + size_t(pitch) * y)[x] = icon::pixel(x, y);
    }

    // With its key the game would go on streaming the picture, so ours is made as one without.
    static uintptr_t onKeyed(uintptr_t maker, uintptr_t texture, uint64_t key, const uint32_t* size, uint32_t flags) {
        if (key != kKey) return theirKeyed_(maker, texture, key, size, flags);
        return reinterpret_cast<Plain>(game::at(kPlain))(maker, texture_, 0, size, flags);
    }

    static inline std::atomic<uintptr_t> texture_ = 0;
    static inline Keyed theirKeyed_;
};
