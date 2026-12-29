// Test only: another mod that shows pictures of its own. It takes the game's two picture functions before larp-tv does, and
// passes everything on, and counts the calls so the log shows that it still gets them.
#include <atomic>
#include "game.h"

using ByKey = uintptr_t (*)(const void*, const void*, uint64_t, const float*);
using SizeOf = float* (*)(float*, uint64_t);
static ByKey theirByKey;
static SizeOf theirSizeOf;
static std::atomic<int> drawn, sized;
static HMODULE me;

static uintptr_t onByKey(const void* drawer, const void* how, uint64_t key, const float* area) { return ++drawn, theirByKey(drawer, how, key, area); }
static float* onSizeOf(float* size, uint64_t key) { return ++sized, theirSizeOf(size, key); }

static void scriptMain() {
    const auto hook = [](uint32_t rva, auto mine, auto& theirs) {
        return hookInstall(me, reinterpret_cast<void*>(game::at(rva)), reinterpret_cast<void*>(mine), reinterpret_cast<void**>(&theirs), nullptr, 0) > 0;
    };
    const bool first = hook(0x4037A10, onByKey, theirByKey), second = hook(0x15BE960, onSizeOf, theirSizeOf);
    game::log("neighbour: hooked %d %d", first, second);
    for (;;) {
        scriptWait(10000);
        game::log("neighbour: %d drawn, %d sized", drawn.load(), sized.load());
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        me = module;
        scriptRegister(module, scriptMain);
    }
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
