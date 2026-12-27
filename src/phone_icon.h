// Our pictures on the phone: the app's icon, and those on its pages. The game looks a picture up by its key and draws nothing
// when it has none; for keys that are ours this gives it our texture. A page also asks how large a picture is, before it
// draws it. The game's own store of pictures stays as it is. A texture is made when its picture is first drawn, and is there
// for as long as the game runs: a picture on the screen may still use it.
#pragma once
#include <atomic>
#include <map>
#include "icon.h"
#include "image.h"
#include "../build/phone_screens.h"

class PhonePictures {
public:
    static constexpr uint64_t kIcon = 0x7F76BAFA77B67264ull;  // APP_ICON_DEFAULT, a grey square that no app of the game has

    struct Size {
        uint16_t width, height;
    };

    // SIZEOF gives the size of the picture with a name. False when the game's code is not as expected: the tile is a grey
    // square then.
    static bool install(HMODULE module, Size (*sizeOf)(std::string_view name)) {
        constexpr uint8_t kByKeyStarts[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCF};
        constexpr uint8_t kMakeStarts[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x60};
        uint8_t make[sizeof kMakeStarts] = {};
        if (!game::read(game::at(kMake), make) || memcmp(make, kMakeStarts, sizeof make)) return false;
        const auto drawIcon = [](uint8_t* pixels, uint32_t pitch) {
            for (int y = 0; y < icon::kSize; ++y)
                for (int x = 0; x < icon::kSize; ++x) reinterpret_cast<uint32_t*>(pixels + size_t(pitch) * y)[x] = icon::pixel(x, y);
        };
        for (const auto& [name, key] : screens::kPictures) pictures_[key].size = sizeOf(name);
        for (const uint64_t key : {kIcon, keyOf("ICON")}) {
            pictures_[key].size = {icon::kSize, icon::kSize};
            if (!draw(key, drawIcon)) return false;
        }
        constexpr uint8_t kSizeStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00, 0x48, 0x85, 0xD2};
        return hookInstall(module, reinterpret_cast<void*>(game::at(kByKey)), reinterpret_cast<void*>(onByKey),
                           reinterpret_cast<void**>(&theirByKey_), kByKeyStarts, sizeof kByKeyStarts) &&
               hookInstall(module, reinterpret_cast<void*>(game::at(kSizeOf)), reinterpret_cast<void*>(onSizeOf),
                           reinterpret_cast<void**>(&theirSizeOf_), kSizeStarts, sizeof kSizeStarts);
    }

    // NAME is as in layouts/phone_app.py, without LTV_. DRAW is as for image::fill.
    template <typename Draw>
    static bool draw(std::string_view name, Draw draw) {
        return PhonePictures::draw(keyOf(name), draw);
    }

private:
    static constexpr uint32_t kByKey = 0x4037A10, kMake = 0x4036F20, kSizeOf = 0x15BE960, kNoSlot = 0x3FFFFF;
    struct alignas(16) Area {
        float sides[4];
    };
    struct Picture {
        std::atomic<uintptr_t> texture;
        Size size;
    };
    struct Drawer {
        uint8_t unknown[0x18];
        uintptr_t maker;
    };
    struct How {
        uint8_t unknown[0x10];
        uint32_t flags;
    };
    using ByKey = uintptr_t (*)(const Drawer*, const How*, uint64_t key, const float* area);
    using Make = uintptr_t (*)(uintptr_t maker, uintptr_t texture, uint32_t fallback, uint32_t flags, uint32_t slot, uint64_t key, const Area*);
    using SizeOf = float* (*)(float* size, uint64_t key);

    static uint64_t keyOf(std::string_view name) {
        for (const auto& picture : screens::kPictures)
            if (name == picture.name) return picture.key;
        return 0;
    }

    template <typename Draw>
    static bool draw(uint64_t key, Draw draw) {
        const auto found = pictures_.find(key);
        if (found == pictures_.end()) return false;
        auto& [texture, size] = found->second;
        if (texture) return image::fill(texture, size.width * 4u, draw);
        const uintptr_t made = image::create(size.width, size.height, image::Colour8);
        if (!image::viewOf(made) || !image::fill(made, size.width * 4u, draw)) return false;
        texture = made;
        return true;
    }

    static float* onSizeOf(float* size, uint64_t key) {
        const auto ours = pictures_.find(key);
        if (ours == pictures_.end()) return theirSizeOf_(size, key);
        size[0] = ours->second.size.width, size[1] = ours->second.size.height;
        return size;
    }

    // With its key the game would go on streaming the picture, so ours is made as one without.
    static uintptr_t onByKey(const Drawer* drawer, const How* how, uint64_t key, const float* area) {
        const auto ours = pictures_.find(key);
        const uintptr_t texture = ours == pictures_.end() ? 0 : ours->second.texture.load();
        if (!texture) return theirByKey_(drawer, how, key, area);
        const Area copy{{area[0], area[1], area[2], area[3]}};
        return reinterpret_cast<Make>(game::at(kMake))(drawer->maker, texture, 0, how->flags, kNoSlot, 0, &copy);
    }

    static inline std::map<uint64_t, Picture> pictures_;  // all keys are there before the hook is
    static inline ByKey theirByKey_;
    static inline SizeOf theirSizeOf_;
};
