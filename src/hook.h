// Hooks on functions of the game that other mods want too.
#pragma once
#include "chain.h"
#include "game.h"

namespace hook {

inline bool isPlugin(uintptr_t at) {
    size_t size = 0;
    const auto start = reinterpret_cast<uintptr_t>(getGameImage(&size));
    HMODULE module = nullptr;
    return !(at >= start && at < start + size) &&
           GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at), &module);
}

// Puts MINE before the game's function at RVA, which starts with STARTS. When another mod has hooked it, MINE goes before that
// mod's function, and THEIRS leads there: so call it for whatever is not ours.
template <typename Function, size_t N>
bool inFront(HMODULE module, uint32_t rva, Function mine, Function& theirs, const uint8_t (&starts)[N]) {
    scriptWait(0);
    const auto read = [](uintptr_t at, void* out, size_t size) { return memRead(reinterpret_cast<const void*>(at), out, size) != FALSE; };
    const auto original = reinterpret_cast<void**>(&theirs);
    const uintptr_t function = game::at(rva);
    if (!chain::isHooked(function, starts, read)) return hookInstall(module, reinterpret_cast<void*>(function), reinterpret_cast<void*>(mine), original, starts, N);
    const uintptr_t other = chain::hookerOf(function, read, isPlugin);
    const bool isIn = other && hookInstall(module, reinterpret_cast<void*>(other), reinterpret_cast<void*>(mine), original, nullptr, 0);
    game::log("another mod has hooked %x: %s", rva, isIn ? "ours goes before its own" : "no way before its own");
    return isIn;
}

}  // namespace hook
