// Throwaway spike: a moving test pattern on TVs. TV_SPIKE=1 makes it place a TV of its own, then visit
// places that have one, and log a line for each picture run.sh should take; without it nothing happens.
#include "screen.h"

struct Place {
    const char* name;
    Vector3 at;
};
static const Place kPlaces[] = {
    {"hotel", {2001.47f, 1588.82f, 25.72f}},   {"watson", {-2202.06f, -5238.58f, 3.50f}},
    {"houseboat", {-785.47f, -1984.69f, 1.31f}}, {"bigday", {-2787.20f, 4519.99f, 24.24f}},
    {"sunrise", {-947.42f, -930.32f, 3.20f}},
};
constexpr uint32_t kGlassA = 0x2F4646CF, kGlassB = 0x150EE289;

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

static uint32_t joaat(const char* text) {
    uint32_t h = 0;
    for (; *text; ++text) {
        h += uint8_t(*text >= 'A' && *text <= 'Z' ? *text + 32 : *text);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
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

static bool isUpright(const game::Object& object) {
    float up[3] = {};
    return game::read(object.entity + 0x60, up) && up[2] > 0.9f;
}

// The two TV models we know, or one built like them: seven materials with the screen glass sixth.
static bool isTv(const game::Object& object) {
    if (object.model == game::kSafehouseTv || object.model == game::kHotelTv) return true;
    const float width = object.size[0] > object.size[1] ? object.size[0] : object.size[1];
    if (width < 0.35f || width > 3.0f || object.size[2] < 0.25f || object.size[2] > 2.0f) return false;
    const uintptr_t group = game::shaderGroupOf(object.entity);
    const auto shaders = group ? game::shadersOf(group) : std::vector<uintptr_t>{};
    uint16_t slot;
    return shaders.size() == 7 && (game::samplerSlot(shaders[5], kGlassA, slot) || game::samplerSlot(shaders[5], kGlassB, slot));
}

static bool findTv(const Vector3& center, float radius, game::Object& tv) {
    bool found = false;
    for (const auto& object : game::objectsNear(center, radius)) {
        if (!isTv(object)) continue;
        const bool upright = isUpright(object);
        game::log("TV %016llx at %.2f %.2f %.2f, %.2f x %.2f x %.2f m, %.1f m away%s", object.model, object.position.x,
                  object.position.y, object.position.z, object.size[0], object.size[1], object.size[2],
                  game::distance(object.position, center), upright ? "" : ", not upright");
        if (upright && (!found || game::distance(object.position, center) < game::distance(tv.position, center))) {
            tv = object;
            found = true;
        }
    }
    return found;
}

// Films a TV from its front (the back of the model's forward axis) or from behind.
class Camera {
public:
    Camera(const game::Object& tv, bool front) {
        float forward[3] = {};
        game::read(tv.entity + 0x50, forward);
        const float side = front ? -1.6f : 1.6f;
        Vector3 target = tv.position, from = tv.position;
        target.z += tv.size[2] / 2;
        from.x += forward[0] * side;
        from.y += forward[1] * side;
        from.z = target.z + 0.1f;
        id_ = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), from, Vector3{}, 50.0f, TRUE, 2);
        CAM::POINT_CAM_AT_COORD(id_, target);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    }
    ~Camera() {
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        CAM::DESTROY_CAM(id_, FALSE);
    }
    Camera(const Camera&) = delete;
    Camera& operator=(const Camera&) = delete;

private:
    int id_ = 0;
};

// run.sh takes the picture when it reads this line.
static void shot(const char* place, const char* what) { game::log("picture tv-%s-%s.png", place, what); }

static void play(Picture& picture, const Screen& screen, uint32_t frames, const char* place, const char* what) {
    LARGE_INTEGER rate, start, end;
    QueryPerformanceFrequency(&rate);
    int64_t spent = 0;
    uint32_t drawn = 0;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        if (!screen.alive()) return game::log("the TV is gone after %u frames", frame);
        QueryPerformanceCounter(&start);
        const bool ok = picture.drawNext([&](uint8_t* pixels, uint32_t pitch) { drawPattern(pixels, pitch, frame); });
        QueryPerformanceCounter(&end);
        spent += end.QuadPart - start.QuadPart;
        drawn += ok;
        screen.show(picture.shown());
        if (frame == frames / 2) shot(place, what);
        scriptWait(33);
    }
    game::log("%s %s: %u of %u frames drawn, %.2f ms each", place, what, drawn, frames, 1000.0 * spent / rate.QuadPart / frames);
}

static void film(Picture& picture, const game::Object& tv, const char* place) {
    Screen screen;
    if (!screen.attach(tv)) {
        game::log("%s: no screen material we know", place);
        return screen.detach();
    }
    {
        const Camera front(tv, true);
        scriptWait(4000);
        shot(place, "before");
        scriptWait(1500);
        play(picture, screen, 120, place, "front");
        if (screen.alive()) screen.restore();
        scriptWait(1000);
        shot(place, "restored");
        scriptWait(1500);
    }
    {
        const Camera back(tv, false);
        play(picture, screen, 90, place, "back");
    }
    screen.detach();
}

static void filmOurOwn(Picture& picture, const Vector3& player) {
    Vector3 at = player;
    at.z += 4.0f;
    Object placed;
    if (!spawnObject(game::kSafehouseTv, at, &placed)) return game::log("own: the game placed no TV");
    ENTITY::FREEZE_ENTITY_POSITION(placed, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(placed, at, FALSE, FALSE, FALSE, 0.0f);
    scriptWait(1500);
    game::Object tv;
    if (findTv(at, 6.0f, tv)) film(picture, tv, "own");
    else game::log("own: the placed TV was not found");
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&placed));
}

static void visit(Picture& picture, const Ped& me, const Place& place) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, place.at, FALSE, FALSE, FALSE, 0.0f);
    game::Object tv;
    for (int second = 0; second < 9; ++second) {
        scriptWait(1000);
        if (second >= 4 && findTv(place.at, 15.0f, tv)) return film(picture, tv, place.name);
    }
    game::log("%s: no upright TV", place.name);
}

static void scriptMain() {
    char on[8] = {};
    if (!GetEnvironmentVariableA("TV_SPIKE", on, sizeof on) || on[0] != '1') return;
    if (!game::buildIsKnown()) return;
    game::log("ready, waiting for the player");
    waitForPlayer();

    const Ped me = PLAYER::PLAYER_PED_ID();
    const Vector3 home = ENTITY::GET_ENTITY_COORDS(me, TRUE);
    game::log("player at %.1f %.1f %.1f", home.x, home.y, home.z);
    Picture picture;
    if (!picture.create()) return game::log("RESULT the game made no textures");
    ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);
    filmOurOwn(picture, home);
    for (const Place& place : kPlaces) visit(picture, me, place);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, home, FALSE, FALSE, FALSE, 0.0f);
    ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
    scriptWait(2000);
    picture.release();
    game::log("RESULT done, textures released");
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, scriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
