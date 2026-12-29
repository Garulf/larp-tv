// Who has hooked a function before us. ViceHook lets one plugin hook a function, and puts a jump over its first five bytes. A
// second one can still get the calls first, by hooking the other's function at the end of that jump.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace chain {

constexpr size_t kJump = 5;

// Where the jump at AT goes, 0 when there is none. READ(address, void* out, size) is false for what is not memory.
template <typename Read>
uintptr_t jumpFrom(uintptr_t at, Read read) {
    uint8_t code[kJump] = {};
    int32_t distance = 0;
    uint8_t indirect[6] = {};
    uint64_t target = 0;
    if (read(at, code, sizeof code) && code[0] == 0xE9) {
        memcpy(&distance, code + 1, sizeof distance);
        return at + kJump + intptr_t(distance);
    }
    if (!read(at, indirect, sizeof indirect) || indirect[0] != 0xFF || indirect[1] != 0x25) return 0;
    memcpy(&distance, indirect + 2, sizeof distance);
    return read(at + sizeof indirect + intptr_t(distance), &target, sizeof target) ? uintptr_t(target) : 0;
}

// Is this the function that starts with EXPECTED, but for a jump over its start?
template <size_t N, typename Read>
bool isHooked(uintptr_t at, const uint8_t (&expected)[N], Read read) {
    static_assert(N > kJump);
    uint8_t rest[N - kJump];
    return jumpFrom(at, read) && read(at + kJump, rest, sizeof rest) && !memcmp(rest, expected + kJump, sizeof rest);
}

// The function that a hook at AT leads to: the first place on the way that ISPLUGIN(address) knows. 0 when there is none.
template <typename Read, typename IsPlugin>
uintptr_t hookerOf(uintptr_t at, Read read, IsPlugin isPlugin) {
    constexpr int kMostJumps = 8;
    for (int i = 0; i < kMostJumps; ++i) {
        at = jumpFrom(at, read);
        if (!at || isPlugin(at)) return at;
    }
    return 0;
}

}  // namespace chain
