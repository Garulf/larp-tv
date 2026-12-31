// A remote for TVs the game doesn't offer one for.
#pragma once
#include "focus_controls.h"
#include "remote.h"
#include "world.h"
#include <xinput.h>

namespace focus {

inline Vector3 middleOf(const game::Object& tv) {
    Vector3 middle = tv.position;
    middle.z += tv.size[2] * 0.5f;
    return middle;
}

inline bool visible(const Vector3& eye, const game::Object& tv) {
    const Vector3 middle = middleOf(tv);
    VhRayHit hit{};
    const int result = raycast(&eye, &middle, VH_RAY_ALL, PLAYER::PLAYER_PED_ID(), VH_RAY_GLASS_STOPS, &hit);
    // Static interior props can return a hit on the glass without an entity handle.
    return result == 0 || (result == 1 && game::distance(hit.pos, middle) <= 0.15f + std::min(tv.size[1], 0.35f));
}

class Remote {
public:
    const game::Object& target() const { return target_; }

    void clear() {
        if (camera_) {
            if (CAM::IS_CAM_RENDERING(camera_)) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
            if (CAM::DOES_CAM_EXIST(camera_)) CAM::DESTROY_CAM(camera_, FALSE);
            camera_ = 0;
        }
        hidden_ = false;
        heldSince_ = 0;
        buttons_ = {};
    }

    Action frame(HMODULE module, const Vector3& player, bool blocked, uintptr_t powered, int volume, const char* notice,
                 const std::vector<remote::Set>& sets) {
        const bool pad = keyIsDown(VK_GAMEPAD_LEFT_TRIGGER);
        const bool held = pad || keyIsDown(VK_RBUTTON);
        if (!held) waitForRelease_ = false;
        if (blocked) nextScan_ = 0;  // a TV may have been placed or taken away in the menu
        if (blocked || waitForRelease_ || (!held && !camera_)) return clear(), Action::None;
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (gameState(nullptr) || !PED::IS_PED_ON_FOOT(me) || WEAPON::IS_PED_ARMED(me, 7) || PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, TRUE) ||
            (!camera_ && !CAM::IS_GAMEPLAY_CAM_RENDERING())) return clear(), Action::None;

        const uint64_t now = GetTickCount64();
        if (!heldSince_) heldSince_ = now;
        if (now - heldSince_ < 100) return Action::None;  // let the TV script offer its own buttons first
        if (remote::theRemote.hasPrompt()) return clear(), Action::None;
        if (camera_) {
            if (!CAM::IS_CAM_RENDERING(camera_) || powered != target_.entity || game::distance(player, stoodAt_) > 0.8f || !stillHere(target_))
                return clear(), Action::None;
        } else {
            pad_ = pad;
            if (!aim(player, now, sets)) {
                buttons_ = {};
                return Action::None;
            }
        }

        const bool on = powered == target_.entity;
        const auto action = read(module);
        if (action == Action::Watch && camera_) {
            waitForRelease_ = held;
            return clear(), Action::None;
        }
        if (action == Action::Watch && (on || !*notice)) watch(player);
        if (action == Action::Hide && camera_) hidden_ = !hidden_;
        if (!hidden_) draw(on, volume, notice);
        if (action == Action::Watch) return camera_ && !on ? Action::Power : Action::None;
        if (action == Action::Hide) return Action::None;
        if (action == Action::Power && camera_) clear();
        return action;
    }

private:
    static bool stillHere(const game::Object& tv) {
        game::Object current;
        return game::describe(tv.entity, current) && current.model == tv.model && game::distance(current.position, tv.position) < 0.1f &&
               world::isUpright(current);
    }

    static bool movieScreen(const game::Object& tv, const std::vector<remote::Set>& sets) {
        const auto here = [&](const auto& set) { return set.movie != remote::kNoMovie && game::distance(set.position, tv.position) < 0.5f; };
        return std::ranges::any_of(sets, here) && MovieSwap::playsMovie(tv.entity) && game::shaderGroupOf(tv.entity);
    }

    bool aim(const Vector3& player, uint64_t now, const std::vector<remote::Set>& sets) {
        // Only the pool walk finds props without a script handle. Reuse it across frames and repeated pulls.
        if (now >= nextScan_ || game::distance(player, scannedAt_) > 3.0f) {
            scannedAt_ = player;
            nextScan_ = now + 4000;
            nearby_.clear();
            for (const auto& tv : game::objectsNear(player, kReach + 4))
                if ((world::isTv(tv) || movieScreen(tv, sets)) && world::isUpright(tv)) nearby_.push_back(tv);
        }
        if (nearby_.empty()) return false;
        const Vector3 eye = world::playersEye(), look = world::playersLook();
        float best = -1;
        for (const auto& tv : nearby_) {
            Vector3 back;
            if (!game::read(tv.entity + 0x50, back)) continue;
            const float cost = score(player, eye, look, middleOf(tv), back, tv.size[0]);
            if (cost < 0 || (best >= 0 && cost >= best) || !stillHere(tv) || !visible(eye, tv)) continue;
            target_ = tv;
            back_ = back;
            best = cost;
        }
        return best >= 0;
    }

    void watch(const Vector3& player) {
        const Vector3 middle = middleOf(target_);
        const Vector3 from = world::along(middle, back_, -std::clamp(target_.size[2] * 1.6f, 0.8f, 3.0f));
        if (!visible(from, target_)) return;
        camera_ = CAM::CREATE_CAMERA_WITH_PARAMS(0x19286a9, from, Vector3{}, 50.0f, TRUE, 2);
        if (!camera_) return;
        stoodAt_ = player;
        CAM::POINT_CAM_AT_COORD(camera_, middle);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    }

    Action read(HMODULE module) {
        struct Binding { Action action; int key, pad; unsigned mask; };
        constexpr Binding keys[] = {
            {Action::Power, 'B', VK_GAMEPAD_B, XINPUT_GAMEPAD_B},
            {Action::Next, VK_RIGHT, VK_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT},
            {Action::Previous, VK_LEFT, VK_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT},
            {Action::Louder, VK_UP, VK_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP},
            {Action::Quieter, VK_DOWN, VK_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN},
            {Action::Watch, 'C', VK_GAMEPAD_A, XINPUT_GAMEPAD_A},
            {Action::Hide, 'F', VK_GAMEPAD_X, XINPUT_GAMEPAD_X},
        };
        unsigned down = 0, mask = 0;
        for (auto binding : keys) {
            if (binding.action == Action::Hide && !camera_) continue;
            if (keyIsDown(binding.key) || keyIsDown(binding.pad)) down |= Buttons::bit(binding.action);
            blockGameKey(binding.key);
            mask |= binding.mask;
        }
        holdGamePad(module, "larp-tv", mask);
        return buttons_.pressed(target_.entity, down);
    }

    void draw(bool on, int volume, const char* notice) const {
        const float top = camera_ ? 0.735f : 0.77f;
        drawRect(0.690f, top, 0.27f, 0.945f - top, 0x101418DF);
        drawRect(0.690f, top, 0.003f, 0.945f - top, 0xFF3355FF);
        char title[96];
        std::snprintf(title, sizeof title, "TV     %d%%", volume);
        drawText(!on && *notice ? notice : title, 0.705f, top + 0.012f, 0.021f, 0xFFFFFFFF, 0);
        drawText(pad_ ? "D-pad left / right     Channel" : "Left / Right     Channel", 0.705f, top + 0.05f, 0.019f, 0xFFFFFFFF, 0);
        drawText(pad_ ? "D-pad up / down     Volume" : "Up / Down     Volume", 0.705f, top + 0.085f, 0.019f, 0xFFFFFFFF, 0);
        std::snprintf(title, sizeof title, "%s     %s          B     Turn %s", pad_ ? "A" : "C", camera_ ? "Exit" : "Watch", on ? "off" : "on");
        drawText(title, 0.705f, top + 0.12f, 0.019f, 0xFFFFFFFF, 0);
        if (camera_) drawText(pad_ ? "X     Hide controls" : "F     Hide controls", 0.705f, top + 0.155f, 0.019f, 0xFFFFFFFF, 0);
    }

    Buttons buttons_;
    std::vector<game::Object> nearby_;
    game::Object target_;
    Vector3 scannedAt_, back_, stoodAt_;
    uint64_t heldSince_ = 0, nextScan_ = 0;
    int camera_ = 0;
    bool hidden_ = false, pad_ = false, waitForRelease_ = false;
};

}  // namespace focus
