// Test only: stands before the TV of the apartment the story uses in chapter 3, for a test of the game's own remote with the build players get.
#include <string>
#include "world.h"

static HMODULE me_;

static std::string besideMe(const char* name) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(me_, path, sizeof path);
    const std::string whole = path;
    return whole.substr(0, whole.rfind('\\') + 1) + name;
}

static void goTo(float x, float y, float z) {
    Vector3 at{};
    at.x = x;
    at.y = y;
    at.z = z;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(PLAYER::PLAYER_PED_ID(), at, FALSE, FALSE, FALSE, 0.0f);
}

static void standAt(const game::Object& tv) {
    const Ped me = PLAYER::PLAYER_PED_ID();
    float forward[3] = {};
    game::read(tv.entity + 0x50, forward);
    ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);
    goTo(tv.position.x - forward[0] * 1.8f, tv.position.y - forward[1] * 1.8f, tv.position.z + 0.6f);
    ENTITY::SET_ENTITY_HEADING(me, std::atan2(-forward[0], forward[1]));
    scriptWait(4000);
    ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
    vh::invoke<void>(0x19A22EB794602C16ull, 0.0f, -0.1f);  // camera behind the player
}

static void scriptMain() {
    if (!game::buildIsKnown()) return;
    for (int steady = 0; steady < 16; steady = world::isPlaying() ? steady + 1 : 0) scriptWait(500);
    const Ped me = PLAYER::PLAYER_PED_ID();
    ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);  // nothing to stand on until the place has loaded
    goTo(-465.4f, 1229.1f, 9.0f);
    game::Object tv;
    for (int tries = 0; !world::nearestTv(world::player(), 20.0f, tv); ++tries) {
        if (tries == 40) return game::log("no TV in the apartment");
        scriptWait(1000);
    }
    standAt(tv);
    game::log("standing before the TV %016llx", static_cast<unsigned long long>(tv.model));
    const std::string again = besideMe("stand-again.txt");
    for (;; scriptWait(200))
        if (DeleteFileA(again.c_str()) && world::nearestTv(world::player(), 20.0f, tv)) {
            standAt(tv);
            game::log("standing again");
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
