// Test only: another mod that shows pictures of its own. It takes the game's two picture functions before larp-tv does, and
// passes everything on, and counts the calls so the log shows that it still gets them. It also takes every place that ViceHook
// has left for listeners to the phone's messages, and logs those of the phone's own channel.
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>
#include "game.h"

using ByKey = uintptr_t (*)(const void*, const void*, uint64_t, const float*);
using SizeOf = float* (*)(float*, uint64_t);
static ByKey theirByKey;
static SizeOf theirSizeOf;
static std::atomic<int> drawn, sized;
static HMODULE me;

static uintptr_t onByKey(const void* drawer, const void* how, uint64_t key, const float* area) { return ++drawn, theirByKey(drawer, how, key, area); }
static float* onSizeOf(float* size, uint64_t key) { return ++sized, theirSizeOf(size, key); }

struct Message {
    uint32_t event, param;
};
static std::mutex mutex;
static std::vector<Message> messages;

template <int Number>
static void onPeek(uint64_t, const uint64_t* args, int count, const uint64_t* result) {
    uint64_t cells[2];
    if (Number || count < 2 || !result || !(result[0] & 0xFF) || uint32_t(args[0]) != 0xC44A10D7 || !game::read(args[1], cells)) return;  // CELLPHONE
    std::lock_guard lock(mutex);
    if (messages.size() < 64) messages.push_back({uint32_t(cells[0]), uint32_t(cells[1])});
}
static std::vector<Message> takeMessages() {
    std::lock_guard lock(mutex);
    return std::exchange(messages, {});
}

template <int... Numbers>
static int listen(std::integer_sequence<int, Numbers...>) { return (int(nativeWatch(0x0D8086C86FDC8EFCull, onPeek<Numbers>)) + ...); }

static void scriptMain() {
    const auto hook = [](uint32_t rva, auto mine, auto& theirs) {
        return hookInstall(me, reinterpret_cast<void*>(game::at(rva)), reinterpret_cast<void*>(mine), reinterpret_cast<void**>(&theirs), nullptr, 0) > 0;
    };
    const bool first = hook(0x4037A10, onByKey, theirByKey), second = hook(0x15BE960, onSizeOf, theirSizeOf);
    game::log("neighbour: hooked %d %d", first, second);
    scriptWait(10000);  // the player's other mods first
    game::log("neighbour: took the last %d places for listeners", listen(std::make_integer_sequence<int, 4>()));
    for (int tick = 0;; ++tick) {
        scriptWait(100);
        for (const Message& message : takeMessages()) game::log("neighbour: the phone says %08X %08X", message.event, message.param);
        if (tick % 100 == 0) game::log("neighbour: %d drawn, %d sized", drawn.load(), sized.load());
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
