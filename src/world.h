// The player, the camera, and the TVs around them.
#pragma once
#include <cmath>
#include "game.h"
#include "screen.h"

namespace world {

constexpr uint32_t kGlassA = 0x2F4646CF, kGlassB = 0x150EE289;

inline Vector3 along(const Vector3& from, const Vector3& way, float metres) {
    Vector3 to = from;
    to.x += way.x * metres;
    to.y += way.y * metres;
    to.z += way.z * metres;
    return to;
}

inline Vector3 player() { return ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), TRUE); }

inline bool isPlaying() {
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) return false;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
    return (at.x != 0 || at.y != 0) && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && CAM::IS_SCREEN_FADED_IN();
}

inline Vector3 cameraAt() { return CAM::GET_FINAL_RENDERED_CAM_COORD(); }

// Where the player looks: their own camera, also while the game shows a cinematic one because they stand idle.
inline Vector3 playersEye() { return CAM::GET_GAMEPLAY_CAM_COORD(); }

inline Vector3 playersLook() {
    const Vector3 turn = CAM::GET_GAMEPLAY_CAM_ROT(2);
    Vector3 way{};
    way.x = -std::sin(turn.z) * std::cos(turn.x);
    way.y = std::cos(turn.z) * std::cos(turn.x);
    way.z = std::sin(turn.x);
    return way;
}

inline bool isUpright(const game::Object& object) {
    float up[3] = {};
    return game::read(object.entity + 0x60, up) && up[2] > 0.9f;
}

// The two TV models we know, or one built like them: seven materials with the screen glass sixth.
inline bool isTv(const game::Object& object) {
    if (object.model == game::kSafehouseTv || object.model == game::kHotelTv) return true;
    const float width = object.size[0] > object.size[1] ? object.size[0] : object.size[1];
    if (width < 0.35f || width > 3.0f || object.size[2] < 0.25f || object.size[2] > 2.0f) return false;
    const uintptr_t group = game::shaderGroupOf(object.entity);
    const auto shaders = group ? game::shadersOf(group) : std::vector<uintptr_t>{};
    uint16_t slot;
    return shaders.size() == 7 && (game::samplerSlot(shaders[5], kGlassA, slot) || game::samplerSlot(shaders[5], kGlassB, slot));
}

// Reads every object nearby, so it is for a key press, not for each frame.
inline bool nearestTv(const Vector3& center, float radius, game::Object& tv) {
    bool found = false;
    for (const auto& object : game::objectsNear(center, radius)) {
        if (!isTv(object) || !isUpright(object)) continue;
        if (found && game::distance(object.position, center) >= game::distance(tv.position, center)) continue;
        tv = object;
        found = true;
    }
    return found;
}

// The object at a place that the game has a movie on.
inline bool movieAt(const Vector3& place, float reach, game::Object& tv) {
    for (const auto& object : game::objectsNear(place, reach)) {
        if (!MovieSwap::playsMovie(object.entity)) continue;
        tv = object;
        return true;
    }
    return false;
}

}  // namespace world
