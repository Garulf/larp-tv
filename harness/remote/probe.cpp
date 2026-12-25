// Test only: stands before the hotel's TV and logs what the game's own TV script does while run.sh presses its prompts.
#include <algorithm>
#include <atomic>
#include <string>
#include "world.h"

struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc, retc;
};
using Handler = void (*)(NativeContext*);

struct Watched {
    const char* name;
    uint32_t rva;
};
constexpr Watched kWatched[] = {
    {"SET_BINK_MOVIE", 0x3C12810},        {"PLAY_BINK_MOVIE", 0x3C0FCD0},      {"STOP_BINK_MOVIE", 0x3C173C0},
    {"RELEASE_BINK_MOVIE", 0x3C10830},    {"QUEUE_BINK_MOVIE", 0x3C10090},     {"PAUSE_BINK_MOVIE", 0x3C0FA20},
    {"SET_BINK_MOVIE_VOLUME", 0x3C128E0}, {"BINK_ON_ENTITY", 0x3C17E40},       {"BINK_ON_MAP_ENTITY", 0x3C17ED0},
    {"ATTACH_BINK_AUDIO", 0x3C05A40},     {"BINK_AUDIO_VOLUME", 0x3C13210},    {"CREATE_PROMPT", 0x4504DD0},
    {"ADD_OPTION", 0x44FBFC0},            {"ADD_CALLBACK", 0x4504EA0},         {"CREATE_OPTION", 0x45050E0},
    {"REMOVE_OPTION", 0x450A950},         {"OPTION_ACTIVE", 0x44FF740},
};
constexpr size_t kCreatePrompt = 11;
constexpr uint32_t kScriptNameRva = 0x445E0B0;
constexpr size_t kCount = std::size(kWatched);
static Handler original[kCount];
static std::atomic<bool> listening;
static HMODULE module_;
static uint64_t promptOn[2];  // the entity of the newest prompt

static uint32_t scriptName() {
    uint64_t result[4] = {}, none[4] = {};
    NativeContext context{none, result, 0, 1};
    reinterpret_cast<Handler>(uintptr_t(getGameBase()) + kScriptNameRva)(&context);
    return uint32_t(result[0]);
}

template <size_t I>
static void watch(NativeContext* context) {
    std::string line = kWatched[I].name;
    const int count = std::min(context->argc, 12);
    for (int i = 0; i < count; ++i) {
        char cell[24];
        snprintf(cell, sizeof cell, " %llx", static_cast<unsigned long long>(context->args[i]));
        line += cell;
    }
    if (I == kCreatePrompt && context->argc >= 5) promptOn[0] = context->args[3], promptOn[1] = context->args[4];
    original[I](context);
    if (!listening) return;
    char tail[64];
    snprintf(tail, sizeof tail, " > %llx (script %08x)", static_cast<unsigned long long>(context->ret ? context->ret[0] : 0), scriptName());
    line += tail;
    static std::string last;
    if (line != last) game::log("%s", (last = line).c_str());
}

template <size_t... I>
static void hookAll(std::index_sequence<I...>) {
    const uintptr_t base = uintptr_t(getGameBase());
    ((hookInstall(module_, reinterpret_cast<void*>(base + kWatched[I].rva), reinterpret_cast<void*>(&watch<I>),
                  reinterpret_cast<void**>(&original[I]), nullptr, 0)
          ? void()
          : game::log("not hooked: %s", kWatched[I].name)),
     ...);
}

static void goTo(float x, float y, float z) {
    Vector3 at{};
    at.x = x;
    at.y = y;
    at.z = z;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(PLAYER::PLAYER_PED_ID(), at, FALSE, FALSE, FALSE, 0.0f);
}

// The long flat thing nearest to the TV; the TV itself when there is none.
static game::Object findRemote(const game::Object& tv) {
    game::Object remote = tv;
    float nearest = 100;
    for (const game::Object& object : game::objectsNear(tv.position, 3.0f)) {
        const float across = std::max(object.size[0], object.size[1]), thick = std::min({object.size[0], object.size[1], object.size[2]});
        const float away = game::distance(object.position, tv.position);
        game::log("near the TV: %016llx, %.2f x %.2f x %.2f, %.2f m away", static_cast<unsigned long long>(object.model), object.size[0],
                  object.size[1], object.size[2], away);
        if (across < 0.12f || across > 0.3f || thick > 0.05f || away >= nearest) continue;
        nearest = away;
        remote = object;
    }
    return remote;
}

static void scriptMain() {
    if (!game::buildIsKnown()) return;
    for (int steady = 0; steady < 16; steady = world::isPlaying() ? steady + 1 : 0) scriptWait(500);
    hookAll(std::make_index_sequence<kCount>());
    listening = true;
    game::log("ready");
    goTo(2001.47f, 1588.82f, 25.72f);
    scriptWait(14000);
    game::Object tv;
    if (!world::nearestTv(world::player(), 20.0f, tv)) return game::log("no TV in the hotel");
    float forward[3] = {};
    game::read(tv.entity + 0x50, forward);
    const game::Object remote = findRemote(tv);
    goTo(remote.position.x - forward[0] * 0.75f, remote.position.y - forward[1] * 0.75f, 25.72f);
    ENTITY::SET_ENTITY_HEADING(PLAYER::PLAYER_PED_ID(), std::atan2(-forward[0], forward[1]));
    vh::invoke<void>(0x19A22EB794602C16ull, 0.0f, -0.35f);  // camera behind the player, looking down a little
    game::log("standing before %016llx at %.2f %.2f %.2f", static_cast<unsigned long long>(remote.model), remote.position.x, remote.position.y, remote.position.z);
    uint64_t seen[2] = {};
    while (true) {
        scriptWait(0);
        if (!memcmp(seen, promptOn, sizeof seen)) continue;
        memcpy(seen, promptOn, sizeof seen);
        Entity on;
        static_assert(sizeof on == sizeof seen);
        memcpy(&on, seen, sizeof on);
        if (!ENTITY::DOES_ENTITY_EXIST(on)) continue;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(on, TRUE);
        game::log("a prompt on %llx at %.2f %.2f %.2f, %.2f m from the player", static_cast<unsigned long long>(seen[1]), at.x, at.y, at.z,
                  game::distance(at, world::player()));
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module_ = module, scriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
