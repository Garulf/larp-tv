// Test only: logs how the game's TV script uses movies and how their sound reaches the game's sound engine.
// With tone.txt beside it, the sound of every movie becomes the noise of harness/pattern.py, to hear what the game does to it.
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <utility>
#include "world.h"

struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc, retc;
};
struct Watched {
    uint32_t rva;
    const char* name;
    int args;
};
constexpr Watched kWatched[] = {
    {0x3C12810, "open(name,b,b,i,b,f)", 6},    {0x3C10090, "openChannel(i,i,i,f,f,b)", 6}, {0x3C0FA20, "play(m)", 1},
    {0x3C0FCD0, "stop(m)", 1},                 {0x3C10830, "release(m)", 1},               {0x3C17E40, "picture(e,i,m)", 4},
    {0x3C05A40, "soundFrom(m,e,i)", 4},        {0x3C05AC0, "soundShader(m,e)", 3},         {0x3C173C0, "detach(m)", 1},
    {0x3C13210, "entityVolume(m,e,f,b)", 5},   {0x3C128E0, "volume(m,f)", 2},              {0x3C127C0, "frontend(m,b)", 2},
    {0x3C12890, "setTime(m,f)", 2},            {0x3C08CD0, "at0435(m)", 1},                {0x3C08D90, "getTime(m)", 1},
};
constexpr size_t kCount = std::size(kWatched);
static void (*originals[kCount])(NativeContext*);

static uint32_t scriptNow() {
    uint64_t result[4] = {}, none[4] = {};
    NativeContext context{none, result, 0, 1};
    reinterpret_cast<void (*)(NativeContext*)>(game::at(0x445E0B0))(&context);
    return uint32_t(result[0]);
}

template <size_t I>
static void watched(NativeContext* context) {
    uint64_t a[6] = {};
    for (int i = 0; i < kWatched[I].args; ++i) a[i] = context->args[i];
    originals[I](context);
    static std::atomic<uint64_t> last;
    const uint64_t now = a[0] ^ a[1] * 31 ^ a[2] * 131 ^ a[3] * 1031 ^ a[4] * 7919;
    if (last.exchange(now) == now) return;  // called each frame
    game::log("%lu script %08x %s: %llx %llx %llx %llx %llx %llx -> %x", GetTickCount(), scriptNow(), kWatched[I].name, a[0], a[1], a[2], a[3], a[4], a[5],
              context->ret ? uint32_t(context->ret[0]) : 0);
}

static std::atomic<bool> tone;
static std::atomic<int> blocks;
static int (*openSound)(uint8_t*, int, int, void*, void*, uint8_t*);
static void (*writeSound)(uint8_t*, int, uint32_t);

template <typename T>
static T field(uint8_t* at, size_t offset) {
    T value;
    memcpy(&value, at + offset, sizeof value);
    return value;
}

static int onOpenSound(uint8_t* sound, int b, int c, void* d, void* e, uint8_t* bink) {
    const int result = openSound(sound, b, c, d, e, bink);
    game::log("%lu sound %p of movie %p: %d, %d; ring %u bytes, block %u, result %d", GetTickCount(), sound, bink, b, c, field<uint32_t>(sound, 0x94),
              field<uint32_t>(sound, 0x98), result);
    return result;
}

// Bytes that wait in the ring.
static uint32_t waiting(uint8_t* sound) {
    auto* ring = field<uint8_t*>(sound, 0x6C);
    auto* readers = ring ? field<uint8_t*>(ring, 0x38) : nullptr;
    return readers ? field<uint32_t>(readers, 8) : 0;
}

static void onWriteSound(uint8_t* sound, int block, uint32_t bytes) {
    const int rate = std::max(field<int>(sound, 0x34), field<int>(sound, 0x38)), channels = std::min(field<int>(sound, 0x34), field<int>(sound, 0x38));
    if (tone && bytes) {
        static std::atomic<uint32_t> clock;
        auto* samples = reinterpret_cast<int16_t*>(field<uint8_t*>(sound, 0xA4) + size_t(block) * field<uint32_t>(sound, 0x98));
        const uint32_t frames = bytes / 2 / channels, from = clock.fetch_add(frames);
        for (uint32_t i = 0; i < frames; ++i) {
            const uint32_t at = from + i;
            const float noise = float(int32_t(at * 2654435761u ^ (at * 40503u << 7))) / 2147483648.0f;
            const int16_t value = int16_t(3000 * std::sin(6.2831853f * 440 * (at % rate) / rate) + 3000 * noise);
            for (int c = 0; c < channels; ++c) samples[i * channels + c] = value;
        }
    }
    writeSound(sound, block, bytes);
    if (blocks++ % 64 == 0)
        game::log("%lu block %d of %p: %u bytes at %d Hz x %d, %u bytes wait, thread %lu", GetTickCount(), blocks.load(), sound, bytes, rate, channels,
                  waiting(sound), GetCurrentThreadId());
}

static HMODULE me_;
static std::string besideMe(const char* name) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(me_, path, sizeof path);
    const std::string whole = path;
    return whole.substr(0, whole.rfind('\\') + 1) + name;
}

template <typename F>
static void hook(uint32_t rva, F* mine, F*& theirs) {
    uint8_t starts[8] = {};
    game::read(game::at(rva), starts);
    if (!hookInstall(me_, reinterpret_cast<void*>(game::at(rva)), reinterpret_cast<void*>(mine), reinterpret_cast<void**>(&theirs), starts, 8))
        game::log("can't hook %x", rva);
}

template <size_t... I>
static void hookAll(std::index_sequence<I...>) {
    (hook(kWatched[I].rva, &watched<I>, originals[I]), ...);
}

static void scriptMain() {
    if (!game::buildIsKnown()) return;
    hookAll(std::make_index_sequence<kCount>());
    hook(0x1A9B300, onOpenSound, openSound);
    hook(0xB99000, onWriteSound, writeSound);
    for (int steady = 0; steady < 4; steady = world::isPlaying() ? steady + 1 : 0) scriptWait(500);
    game::log("ready");
    const std::string toneFile = besideMe("tone.txt");
    for (;; scriptWait(200)) {
        const bool now = GetFileAttributesA(toneFile.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (tone.exchange(now) != now) game::log("%lu tone %s", GetTickCount(), now ? "on" : "off");
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        me_ = module;
        scriptRegister(module, scriptMain);
    }
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
