// Test build only (build.sh --selftest): plays a script of key presses through the real menu and asks run.sh for
// a picture at each step.
#pragma once

namespace selftest {

inline void shot(const char* name) { game::log("picture tv-%s.png", name); }

inline void key(DWORD code, const char* text = "") { pressed.push_back({code, text}); }

inline void type(const char* text) {
    for (; *text; ++text) key(0xFFFF, std::string(1, *text).c_str());
}

// Looks at the TV from where the player stood when it was placed, so a TV that faces the wrong way shows its back.
inline void film(const Television& tv) {
    static int camera = 0;
    if (camera) CAM::DESTROY_CAM(camera, FALSE);
    const Vector3 player = world::player();
    Vector3 middle = tv.tv().position;
    const float away = std::max(game::distance(player, middle), 0.1f);
    middle.z += 0.45f;
    Vector3 from = middle;
    from.x += (player.x - middle.x) / away * 1.9f;
    from.y += (player.y - middle.y) / away * 1.9f;
    from.z += 0.25f;
    camera = CAM::CREATE_CAMERA_WITH_PARAMS(0x19286a9 /* DEFAULT_SCRIPTED_CAMERA */, from, Vector3{}, 50.0f, TRUE, 2);
    CAM::POINT_CAM_AT_COORD(camera, middle);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    game::log("filming: TV at %.2f %.2f %.2f, player at %.2f %.2f %.2f", tv.tv().position.x, tv.tv().position.y,
              tv.tv().position.z, player.x, player.y, player.z);
}

inline void teleport(float x, float y, float z) {
    Vector3 at{};
    at.x = x;
    at.y = y;
    at.z = z;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(PLAYER::PLAYER_PED_ID(), at, FALSE, FALSE, FALSE, 0.0f);
}

// The game's own TV in the hotel suite; only works once the suite is loaded.
inline void standBeforeTheHotelTv() {
    game::Object tv;
    if (!world::nearestTv(world::player(), 20.0f, tv)) return game::log("RESULT no TV in the hotel");
    float forward[3] = {};
    game::read(tv.entity + 0x50, forward);
    teleport(tv.position.x - forward[0] * 2.2f, tv.position.y - forward[1] * 2.2f, 25.72f);
}

inline void moveTo(const Television& tv, size_t row) {
    for (size_t at = tv.menuRow(); at < row; ++at) key(VK_DOWN);
    for (size_t at = tv.menuRow(); at > row; --at) key(VK_UP);
}

struct Cost {
    double total = 0, most = 0;
    int frames = 0;
};
inline Cost cost;

inline void frame(Television& tv) {
    const auto began = std::chrono::steady_clock::now();
    tv.frame();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    cost.total += ms;
    cost.most = std::max(cost.most, ms);
    ++cost.frames;
}

inline void report(const Television& tv, const char* what) {
    const auto tick = tv.speaker().heard();
    int loudest = 0;
    if (tick)
        for (const int16_t sample : tick->sound) loudest = std::max(loudest, std::abs(int(sample)));
    game::log("%s: watching %d, %u pictures, %.2f ms each, %u gaps, device %d, tick %d, loudest %d, %zu channels, status '%s'", what,
              tv.watching(), tv.picturesShown(), tv.msPerPicture(), tv.speaker().gaps(), tv.speaker().hasDevice(), tick != nullptr,
              loudest, tv.link().channels().size(), tv.link().status().c_str());
    game::log("%s: %d frames, plugin takes %.2f ms each, at most %.2f", what, cost.frames, cost.total / std::max(cost.frames, 1), cost.most);
    cost = {};
}

struct Step {
    float at;  // seconds after play began
    void (*run)(const Television&);
};

static const Step kSteps[] = {
    {0, [](const Television&) { teleport(-2394.5f, -5664.9f, 3.9f); }},  // open ground, room for the TV and the camera
    {12, [](const Television& tv) { report(tv, "start"); key(VK_PRIOR); }},
    {14, [](const Television& tv) { report(tv, "menu open"); shot("menu"); }},
    {16, [](const Television&) { key(VK_RETURN); }},  // the first channel; there is no TV, so it places one
    {18, [](const Television& tv) { report(tv, "tuning"); film(tv); }},
    {19, [](const Television&) { shot("tuning"); }},
    {32, [](const Television& tv) { report(tv, "live"); shot("live"); }},
    {42, [](const Television& tv) { report(tv, "live 10 s later"); shot("live-later"); }},
    {43, [](const Television&) { key(VK_DOWN); key(VK_RETURN); }},
    {58, [](const Television& tv) { report(tv, "second channel"); shot("second"); }},
    {59, [](const Television&) { key(VK_DOWN); key(VK_RETURN); type("@veritasium"); }},
    {60, [](const Television&) { shot("typing"); }},
    {62, [](const Television&) { key(VK_RETURN); }},
    {72, [](const Television& tv) { report(tv, "added"); shot("added"); key(VK_RETURN); }},
    {88, [](const Television& tv) { report(tv, "third channel"); shot("third"); key(VK_ESCAPE); }},
    {91, [](const Television&) { shot("closed"); }},
    {93, [](const Television&) { key(VK_PRIOR); }},
    {94, [](const Television& tv) { moveTo(tv, 5); key(VK_RETURN); report(tv, "before off"); }},
    {97, [](const Television& tv) { report(tv, "off"); shot("off"); }},
    {98, [](const Television&) { key(VK_ESCAPE); teleport(2001.47f, 1588.82f, 25.72f); }},
    {110, [](const Television&) { standBeforeTheHotelTv(); }},
    {112, [](const Television& tv) { report(tv, "hotel"); key(VK_PRIOR); }},
    {113, [](const Television& tv) { moveTo(tv, 0); key(VK_RETURN); }},
    {114, [](const Television& tv) { film(tv); }},
    {128, [](const Television& tv) { report(tv, "hotel TV"); shot("hotel-3"); moveTo(tv, 7); key(VK_LEFT); key(VK_LEFT); }},
    {131, [](const Television&) { shot("hotel-1"); for (int i = 0; i < 5; ++i) key(VK_RIGHT); }},
    {134, [](const Television& tv) { report(tv, "hotel TV brighter"); shot("hotel-6"); }},
    {136, [](const Television&) { game::log("RESULT done"); }},
};

inline void step(const Television& tv) {
    static const uint64_t began = GetTickCount64();
    static size_t next = 0;
    if (next < std::size(kSteps) && GetTickCount64() - began >= uint64_t(kSteps[next].at * 1000)) kSteps[next++].run(tv);
}

}  // namespace selftest
