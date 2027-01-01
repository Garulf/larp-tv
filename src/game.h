// Game functions and layouts of build 1.0.2.1, ported from viper-mods/mod-in-game-tv and
// viper-community/viper (GPL-3.0-or-later).
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <initializer_list>
#include <vector>
#include "natives.h"

namespace game {

constexpr uint32_t kBuild = 1794606036;
constexpr uint64_t kSafehouseTv = 0x5E8929157760868Eull;
constexpr uint64_t kHotelTv = 0x2EDB4C399C8BFAD6ull;
constexpr size_t kScreenShader = 2;
constexpr uint32_t kScreenSamplers[] = {0xC8E8C282, 0x0149D3C3, 0x0DF47048, 0xAD65ABA5, 0xE5B043D3,
                                        0x8872DFD6, 0x8E0D63EE, 0x7ED318C5, 0xB67260E6, 0x454657CF};
constexpr uint32_t kStreamingRefFlag = 0x20;

struct Site {
    const char* name;
    uint32_t rva;
    uint8_t entry[8];
    bool hookedByLarp;
};

enum SiteId { DescInit, Create, Map, Unmap, Release, SetTexture, GetView, AddRef, ReleaseRef, LookupVar, SiteCount };

constexpr Site kSites[SiteCount] = {
    {"SgaImageDesc_Init", 0x0501F4A0, {0x56, 0x53, 0x44, 0x0f, 0xb7, 0x5c, 0x24, 0x50}, false},
    {"SgaImage_Create", 0x0034BEB0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54}, false},
    {"SgaImage_Map", 0x05121690, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54}, true},
    {"SgaImage_Unmap", 0x04E8ABE0, {0x49, 0x89, 0xc8, 0x48, 0x8b, 0x49, 0x10, 0x48}, true},
    {"SgaImage_Release", 0x04FB0380, {0x56, 0x48, 0x83, 0xec, 0x20, 0x66, 0xb8, 0xff}, false},
    {"grmShader::SetTextureBySlot", 0x04F66840, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec}, false},
    {"grcInstanceData::GetTextureView", 0x04EE12A0, {0x48, 0x8b, 0x04, 0xd1, 0x48, 0x85, 0xc0, 0x79}, false},
    {"StreamingTexRef_AddRef", 0x000E9BE0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57}, false},
    {"StreamingTexRef_ReleaseRef", 0x00108700, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48}, false},
    {"grcEffect::LookupVar", 0x04F29860, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x44}, false},
};

struct MapContext {
    uint8_t* pixels = nullptr;
    uint32_t rowPitch = 0;
    uint32_t slicePitch = 0;
    void* resource12 = nullptr;
    uint32_t mappedSize = 0;
    uint32_t pad1c = 0;
    uint64_t writtenBegin = 0;
    uint64_t writtenEnd = 0;
    uintptr_t image = 0;
    uint32_t subresource = 0;
    uint8_t flags = 2;  // write
    uint8_t pad3d[3] = {};
};
static_assert(offsetof(MapContext, image) == 0x30 && offsetof(MapContext, flags) == 0x3C);

inline void log(const char* format, ...) {
    char line[512];
    va_list args;
    va_start(args, format);
    int n = snprintf(line, sizeof line, "[tv] ");
    vsnprintf(line + n, sizeof line - n, format, args);
    va_end(args);
    logLine(line);
}

inline bool plausible(uintptr_t p) { return p >= 0x10000 && p < 0x7FFFFFFF0000ull && (p & 3) == 0; }

template <typename T>
bool read(uintptr_t at, T& out) {
    return at >= 0x10000 && memRead(reinterpret_cast<const void*>(at), &out, sizeof(T));
}
inline uintptr_t pointerAt(uintptr_t at) {
    uintptr_t p = 0;
    return read(at, p) && plausible(p) ? p : 0;
}

inline uintptr_t at(uint32_t rva) { return reinterpret_cast<uintptr_t>(getGameBase()) + rva; }
template <typename F>
F function(SiteId id) { return reinterpret_cast<F>(at(kSites[id].rva)); }

inline bool buildIsKnown() {
    if (getGameVersion() != kBuild) {
        log("game build %u is not 1.0.2.1: nothing is done", getGameVersion());
        return false;
    }
    bool ok = true;
    for (const Site& site : kSites) {
        uint8_t now[8] = {};
        const bool same = read(at(site.rva), now) && !memcmp(now, site.entry, 8);
        if (!same)
            log("%s starts with %02x %02x %02x %02x %02x%s", site.name, now[0], now[1], now[2], now[3], now[4],
                site.hookedByLarp ? " (larp's hook, expected)" : ": unknown code");
        ok = ok && (same || site.hookedByLarp);
    }
    return ok;
}

struct Object {
    uintptr_t entity = 0;
    uint64_t model = 0;
    Vector3 position;
    float size[3] = {};
    float middleZ = 0;
};

inline float distance(const Vector3& a, const Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return __builtin_sqrtf(x * x + y * y + z * z);
}

struct PackedPosition {
    float x, y, z;
    int16_t cellX, cellY;
};

inline Vector3 unpack(const PackedPosition& packed) {
    Vector3 at{};
    at.x = packed.x + 32.0f * packed.cellX;
    at.y = packed.y + 32.0f * packed.cellY;
    at.z = packed.z;
    return at;
}

inline bool describe(uintptr_t entity, Object& out) {
    PackedPosition packed;
    const uintptr_t archetype = pointerAt(entity + 0x20);
    float low[3], high[3];
    if (!archetype || !read(entity + 0x70, packed) || !read(archetype + 0x60, out.model) ||
        !read(archetype + 0x30, low) || !read(archetype + 0x40, high))
        return false;
    out.entity = entity;
    out.position = unpack(packed);
    out.middleZ = (low[2] + high[2]) * 0.5f;
    for (int i = 0; i < 3; ++i) out.size[i] = high[i] - low[i];
    return true;
}

// Live entities near a point, from the prop pools: 4 dynamic objects, 12 static interior props.
// A pool holds tens of thousands, so it is read in blocks and only what is near is looked at closely.
inline std::vector<Object> objectsNear(const Vector3& center, float radius, std::initializer_list<uint8_t> types = {4, 12}) {
    constexpr uint32_t kBlock = 128;
    std::vector<Object> found;
    for (uint8_t type : types) {
        const uintptr_t pool = pointerAt(at(0x0ABBE7C0) + 8 * type);
        uint32_t stride = 0, capacity = 0, liveMask = 0;
        if (!pool || !read(pool + 0x08, stride) || !read(pool + 0x0C, capacity) || !read(pool + 0x30, liveMask)) continue;
        const uintptr_t storage = pointerAt(pool), flags = pointerAt(pool + 0x28);
        if (!storage || !flags || stride < 0x80 || stride > 0x4000 || !capacity || capacity > (1u << 17)) continue;
        std::vector<uint32_t> flag(capacity);
        if (!memRead(reinterpret_cast<const void*>(flags), flag.data(), capacity * sizeof(uint32_t))) continue;
        const auto isLive = [&](uint32_t i) { return (liveMask & ~flag[i]) == 0; };
        std::vector<uint8_t> block(size_t(stride) * kBlock);
        for (uint32_t first = 0; first < capacity; first += kBlock) {
            const uint32_t count = capacity - first < kBlock ? capacity - first : kBlock;
            uint32_t live = 0;
            for (uint32_t i = first; i < first + count; ++i) live += isLive(i);
            if (!live) continue;
            const uintptr_t from = storage + uintptr_t(stride) * first;
            const bool whole = memRead(reinterpret_cast<const void*>(from), block.data(), size_t(stride) * count);
            for (uint32_t i = 0; i < count; ++i) {
                if (!isLive(first + i)) continue;
                PackedPosition packed;
                if (whole) memcpy(&packed, block.data() + size_t(stride) * i + 0x70, sizeof packed);
                if (whole && distance(unpack(packed), center) > radius) continue;
                Object object;
                if (describe(from + uintptr_t(stride) * i, object) && distance(object.position, center) <= radius) found.push_back(object);
            }
        }
    }
    return found;
}

inline bool holdsShaders(uintptr_t drawable) {
    const uintptr_t group = pointerAt(drawable + 0x10);
    uint16_t count = 0;
    return group && read(group + 0x18, count) && count && count <= 512 && pointerAt(group + 0x10) &&
           pointerAt(drawable + 0x50);
}

inline uintptr_t shaderGroupOf(uintptr_t entity) {
    const uintptr_t handler = pointerAt(entity + 0x28);
    if (!handler) return 0;
    if (holdsShaders(handler)) return pointerAt(handler + 0x10);
    const uintptr_t drawable = pointerAt(handler + 0x08);
    return drawable && holdsShaders(drawable) ? pointerAt(drawable + 0x10) : 0;
}

inline std::vector<uintptr_t> shadersOf(uintptr_t group) {
    uint16_t count = 0;
    std::vector<uintptr_t> shaders;
    const uintptr_t list = pointerAt(group + 0x10);
    if (!list || !read(group + 0x18, count)) return shaders;
    for (uint16_t i = 0; i < count && i < 64; ++i) shaders.push_back(pointerAt(list + 8 * i));
    return shaders;
}

inline bool samplerSlot(uintptr_t shader, uint32_t sampler, uint16_t& slot) {
    const uintptr_t technique = shader ? pointerAt(shader) : 0;
    const uintptr_t effect = technique ? pointerAt(technique) : 0;
    if (!effect) return false;
    const uint8_t index = function<uint8_t (*)(uintptr_t, uint32_t, uint8_t)>(LookupVar)(effect, sampler, 0);
    uint8_t count = 0;
    const uintptr_t locals = pointerAt(effect + 0x50);
    return index && read(effect + 0x04, count) && index <= count && locals &&
           read(locals + 16 * (index - 1) + 8, slot);
}

}  // namespace game
