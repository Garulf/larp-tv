// Textures that the game makes for us and that we fill ourselves.
#pragma once
#include "game.h"

namespace image {

enum Format : uint8_t { Float16 = 10, Colour8 = 29 };  // as in DXGI; Colour8 is for the colours of a screen
inline uint32_t bytesPerPixel(Format format) { return format == Float16 ? 8 : 4; }

inline uintptr_t viewOf(uintptr_t image) { return game::plausible(image) ? game::pointerAt(image + 0x28) : 0; }

inline uintptr_t create(uint16_t width, uint16_t height, Format format) {
    uint8_t desc[14] = {}, zero[16] = {};
    using Init = bool (*)(uint8_t*, uint8_t, uint16_t, uint16_t, uint8_t, uint8_t, uint8_t, uint16_t, uint8_t);
    using Make = uintptr_t (*)(uint64_t, const uint8_t*, int, int, const uint8_t*, uint32_t, uint8_t, const uint8_t*, const int*, uint8_t*);
    game::function<Init>(game::DescInit)(desc, 0, 0, 0, 1, 0, 255, 1, 1);
    memcpy(desc, &width, 2);
    memcpy(desc + 2, &height, 2);
    desc[7] = format;
    desc[8] = 0;
    return game::function<Make>(game::Create)(0, desc, 2, 2, nullptr, 0x108, 1, zero, nullptr, nullptr);
}

inline void release(uintptr_t image) {
    if (game::plausible(image)) game::function<void (*)(uintptr_t)>(game::Release)(image);
}

// DRAW gets the first pixel and the bytes from one row to the next. False when a row has less than ROWBYTES.
template <typename Draw>
bool fill(uintptr_t image, uint32_t rowBytes, Draw draw) {
    game::MapContext map;
    map.image = image;
    if (!game::function<bool (*)(game::MapContext*)>(game::Map)(&map)) return false;
    const bool ok = map.pixels && map.rowPitch >= rowBytes;
    if (ok) draw(map.pixels, map.rowPitch);
    game::function<void (*)(game::MapContext*)>(game::Unmap)(&map);
    return ok;
}

}  // namespace image
