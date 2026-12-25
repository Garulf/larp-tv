// Throwaway spike: a moving test pattern on the safehouse TV. TV_SPIKE=1 makes it teleport there and
// save pictures; without it the plugin does nothing.
#include "screen.h"

static const Vector3 kSofa{-2349.85f, -5527.26f, 7.02f};
static const Vector3 kTv{-2351.61f, -5527.26f, 6.62f};
constexpr float kFacingTv = 1.5707963f;  // radians, towards -X

static void drawPattern(uint8_t* pixels, uint32_t pitch, uint32_t frame) {
    static const uint32_t bars[] = {0xFFFFFFFF, 0xFF00FFFF, 0xFFFFFF00, 0xFF00FF00, 0xFFFF00FF, 0xFF0000FF, 0xFFFF0000, 0xFF202020};
    const uint32_t boxX = frame * 8 % (Picture::kWidth - 160), shift = frame * 4;
    std::vector<uint32_t> row(Picture::kWidth);
    for (uint32_t y = 0; y < Picture::kHeight; ++y) {
        for (uint32_t x = 0; x < Picture::kWidth; ++x) {
            const bool box = y >= 280 && y < 440 && x >= boxX && x < boxX + 160;
            row[x] = box ? 0xFF000000 : bars[((x + shift) / 160) % 8];
        }
        memcpy(pixels + size_t(pitch) * y, row.data(), Picture::kWidth * 4);
    }
}

static void waitForPlayer() {
    int steady = 0;
    while (steady < 16) {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vector3 p = me.valid() ? ENTITY::GET_ENTITY_COORDS(me, TRUE) : Vector3{};
        const bool playing = me.valid() && (p.x != 0 || p.y != 0) && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && CAM::IS_SCREEN_FADED_IN();
        steady = playing ? steady + 1 : 0;
        scriptWait(500);
    }
}

static bool findTv(game::Object& tv) {
    for (int attempt = 0; attempt < 60; ++attempt) {
        const auto props = game::objectsNear(kTv, 12.0f);
        for (const auto& object : props)
            if (object.model == game::kSafehouseTv || object.model == game::kHotelTv) {
                tv = object;
                return true;
            }
        if (attempt % 20 == 19) {
            game::log("no known TV among %zu objects near the safehouse TV", props.size());
            for (const auto& o : props)
                if (o.size[2] > 0.4f && o.size[2] < 1.5f && (o.size[0] > 0.8f || o.size[1] > 0.8f))
                    game::log("  %016llx %.2f x %.2f x %.2f m, %.1f m away", o.model, o.size[0], o.size[1], o.size[2], game::distance(o.position, kTv));
        }
        scriptWait(500);
    }
    return false;
}

static void shot(const char* name) {
    game::log("picture %s: request %d", name, captureScreen(name, FALSE));
}

static void play(Picture& picture, const Screen& screen, uint32_t frames, const char* early, const char* late) {
    LARGE_INTEGER rate, start, end;
    QueryPerformanceFrequency(&rate);
    int64_t spent = 0;
    uint32_t drawn = 0;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        if (!screen.alive()) {
            game::log("the TV is gone after %u frames", frame);
            return;
        }
        QueryPerformanceCounter(&start);
        const bool ok = picture.drawNext([&](uint8_t* pixels, uint32_t pitch) { drawPattern(pixels, pitch, frame); });
        QueryPerformanceCounter(&end);
        spent += end.QuadPart - start.QuadPart;
        drawn += ok;
        screen.show(picture.shown());
        if (frame == frames / 3) shot(early);
        if (frame == frames * 2 / 3) shot(late);
        scriptWait(33);
    }
    game::log("%u of %u frames drawn, %.2f ms each, row pitch %u", drawn, frames, 1000.0 * spent / rate.QuadPart / frames, picture.pitch());
}

static void scriptMain() {
    char on[8] = {};
    if (!GetEnvironmentVariableA("TV_SPIKE", on, sizeof on) || on[0] != '1') return;
    if (!game::buildIsKnown()) return;
    game::log("ready, waiting for the player");
    waitForPlayer();

    const Ped me = PLAYER::PLAYER_PED_ID();
    const Vector3 from = ENTITY::GET_ENTITY_COORDS(me, TRUE);
    game::log("player at %.1f %.1f %.1f, going to the safehouse", from.x, from.y, from.z);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, kSofa, FALSE, FALSE, FALSE, 0.0f);
    ENTITY::SET_ENTITY_HEADING(me, kFacingTv);

    game::Object tv;
    Picture picture;
    Screen screen;
    if (!findTv(tv)) return game::log("RESULT no TV found"), shot("tv-none.png");
    game::log("TV %llx at %.2f %.2f %.2f, %.2f x %.2f x %.2f m", tv.model, tv.position.x, tv.position.y, tv.position.z, tv.size[0], tv.size[1], tv.size[2]);
    scriptWait(4000);
    shot("tv-0-before.png");
    scriptWait(1500);
    if (!screen.attach(tv)) return game::log("RESULT the TV has no screen material we know"), screen.detach();
    if (!picture.create()) return game::log("RESULT the game made no textures"), screen.detach();

    play(picture, screen, 300, "tv-1-pattern.png", "tv-2-pattern.png");
    if (screen.alive()) screen.restore();
    scriptWait(3000);
    shot("tv-3-restored.png");
    scriptWait(1500);
    play(picture, screen, 900, "tv-4-again.png", "tv-5-again.png");
    screen.detach();
    scriptWait(2000);
    picture.release();
    game::log("RESULT done, textures released");
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, scriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
