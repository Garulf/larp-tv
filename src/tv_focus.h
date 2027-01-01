// The game chooses the focus target and dispatches actions through the player's TV prompt.
#pragma once
#include "remote.h"
#include "world.h"

namespace remote {

class TvFocus {
    static constexpr uint64_t kCheckScreen = 0x80A59E1951907606ull, kSetInteraction = 0xB814DD7D7D67D47Dull;
    static constexpr uint32_t kHomeRemote = 0xF6984DEC, kInteractLockOn = 0xF8982F00;
    static constexpr float kReach = 6;
    struct Screen {
        Entity tv;
        bool home = false, enabled = false;
    };

    // The TV script checks each streamed screen and then assigns a remote to some of them.
    static void observe(uint64_t native, const uint64_t* args, int argc, const uint64_t*) {
        if (argc < 2 || (native == kSetInteraction && (argc < 4 || uint32_t(args[3]) != kHomeRemote))) return;
        if (!Remote::isTvScript()) return;
        std::lock_guard lock(mutex_);
        if (pending_.size() < 256) pending_.push_back({{args[0], args[1]}, native == kSetInteraction});
    }

public:
    static void install() {
        if (!nativeWatch(kSetInteraction, observe) || !nativeWatch(kCheckScreen, observe))
            game::log("cannot follow TV registrations");
    }

    static void placed(Entity tv) {
        std::lock_guard lock(mutex_);
        pending_.push_back({tv});
    }

    void leave() {
        close();
        for (auto& screen : screens_)
            if (screen.enabled && ENTITY::DOES_ENTITY_EXIST(screen.tv)) enable(screen, false);
    }

    void close() {
        removePrompt();
        if (context_) vh::invoke<BOOL>(0xB02B860C01D73770ull, std::exchange(context_, 0));
        if (camera_) {
            if (CAM::IS_CAM_RENDERING(camera_)) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
            if (CAM::DOES_CAM_EXIST(camera_)) CAM::DESTROY_CAM(camera_, FALSE);
            camera_ = 0;
        }
        if (target_.valid()) nextCheck_ = 0;
        target_ = {};
    }

    bool focused(const Vector3& player, bool busy) {
        if (!theRemote.available()) return false;
        if (GetTickCount64() >= nextCheck_) update(player);
        if (!nearby_ && !target_.valid()) return false;
        if (busy || gameState(nullptr)) return close(), false;
        const Ped ped = PLAYER::PLAYER_PED_ID();
        if (!PED::IS_PED_ON_FOOT(ped) || WEAPON::IS_PED_ARMED(ped, 7) || PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(ped, TRUE))
            return close(), false;
        if (camera_) {
            if (!CAM::IS_CAM_RENDERING(camera_) || !ENTITY::DOES_ENTITY_EXIST(target_) || game::distance(player, started_) > 0.8f)
                return close(), false;
            return true;
        }
        const auto index = PLAYER::GET_PLAYER_INDEX();
        Entity focus{};
        bool locked = PLAYER::GET_PLAYER_INTERACTION_TARGET_ENTITY(index, reinterpret_cast<Any>(&focus), FALSE, FALSE);
        if (!locked && !target_.valid() && PAD::IS_CONTROL_PRESSED(0, kInteractLockOn) && PLAYER::_IS_PLAYER_FREE_FOCUSING(index)) {
            focus = freeFocus(index, ped);
            locked = focus.valid();
        }
        if (locked && focus != target_) {
            close();
            const auto screen = std::ranges::find(screens_, focus, &Screen::tv);
            if (screen == screens_.end() || !screen->enabled || screen->home || !ENTITY::DOES_ENTITY_EXIST(focus)) return false;
            at_ = ENTITY::GET_ENTITY_COORDS(focus, TRUE);
            target_ = focus;
            // The object lock competes with the TV context for Watch and Channels.
            enable(*screen, false);
        } else if (!locked) {
            if (!target_.valid()) return false;
            if (!PAD::IS_CONTROL_PRESSED(0, kInteractLockOn) || !ENTITY::DOES_ENTITY_EXIST(target_) || !ENTITY::IS_ENTITY_ON_SCREEN(target_))
                return close(), false;
        }
        if (game::distance(player, at_) > kReach || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return close(), false;
        return true;
    }

    bool hasTarget() const { return target_.valid(); }
    Vector3 position() const { return at_; }
    bool closeUp() const { return camera_ != 0; }

    bool screenAtTarget(game::Object& result) const {
        if (!target_.valid() || !ENTITY::DOES_ENTITY_EXIST(target_)) return false;
        // GET_ENTITY_MODEL returns the full model name here. The SDK's Hash drops its upper half.
        const auto model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, target_);
        for (const auto& object : game::objectsNear(at_, 0.2f)) {
            if (object.model != model) continue;
            result = object;
            return true;
        }
        return false;
    }

    void watch(const game::Object& tv, const Vector3& player) {
        Vector3 back{}, up{};
        if (!game::read(tv.entity + 0x50, back) || !game::read(tv.entity + 0x60, up)) return;
        const Vector3 middle = world::along(tv.position, up, tv.middleZ);
        const float distance = std::max(tv.size[0] * 0.9f, tv.size[2] * 1.65f);
        const Vector3 from = world::along(middle, back, -std::clamp(distance, 0.8f, 4.0f));
        camera_ = CAM::CREATE_CAMERA_WITH_PARAMS(0x19286a9, from, Vector3{}, 50.0f, TRUE, 2);
        if (!camera_) return;
        started_ = player;
        CAM::POINT_CAM_AT_COORD(camera_, middle);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    }

    void show(bool on, int volume, const std::string& channel) {
        if (!on && camera_) return close();
        if (prompt_ && on == on_ && volume == volume_ && channel == channel_ && closeUp() == viewing_) return;
        removePrompt();
        if (!context_) context_ = vh::invoke<int>(0xFCF521ABE199E7EFull, 0xAE76A193u, 2, 0);
        if (!context_) return;
        // Like the apartment remote, this group belongs to the player, not the prop.
        prompt_ = vh::invoke<int>(0x4C941FA2C85614FEull, 0xAF7C55A7u, Vector3{}, PLAYER::PLAYER_PED_ID(), Vector3{}, true, false, 0, false, false);
        if (!prompt_) return;
        on_ = on;
        volume_ = volume;
        channel_ = channel;
        viewing_ = closeUp();
        std::string title = label(-522726762, "TV");
        if (!channel.empty()) title = format(-554506529, "TV (~1~)", channel);
        Actions actions;
        if (on) actions.watch = add(kWatchOption, viewing_ ? label(-378727895, "Exit") : label(-1561243931, "Watch"), title);
        actions.power = add(kPowerOption, on ? label(-1749405432, "Turn Off") : label(736082413, "Turn On"), title);
        if (on) {
            actions.volume = add(kVolumeOption, format(1913009406, "Volume (~1~)", std::to_string(volume)), title);
            actions.channels = add(kChannelsOption, label(789891783, "Channels"), title);
        }
        theRemote.bind(actions);
    }

private:
    Entity freeFocus(int index, Ped ped) {
        const auto now = GetTickCount64();
        if (now < nextRay_) return {};
        nextRay_ = now + 100;
        Entity aimed{};
        if (PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(index, reinterpret_cast<Any>(&aimed)) && aimed.valid()) return aimed;
        const auto from = world::playersEye();
        const auto to = world::along(from, world::playersLook(), kReach + 5);
        VhRayHit hit{};
        if (raycast(&from, &to, VH_RAY_ALL, ped, VH_RAY_GLASS_STOPS, &hit) != 1) return {};
        if (hit.entity.valid()) return hit.entity;
        // A map collision can have no script handle even when its screen has one.
        for (const auto& screen : screens_) {
            if (screen.enabled && ENTITY::DOES_ENTITY_EXIST(screen.tv) &&
                game::distance(hit.pos, ENTITY::GET_ENTITY_COORDS(screen.tv, TRUE)) < 0.6f)
                return screen.tv;
        }
        return {};
    }

    static void enable(Screen& screen, bool enabled) {
        OBJECT::SET_OBJECT_TARGETTABLE(screen.tv, enabled);
        OBJECT::_SET_OBJECT_TARGETTABLE_FOCUS(screen.tv, enabled, enabled);
        screen.enabled = enabled;
    }

    void update(const Vector3& player) {
        nextCheck_ = GetTickCount64() + 500;
        std::vector<Screen> pending;
        {
            std::lock_guard lock(mutex_);
            pending.swap(pending_);
        }
        for (auto screen : pending) {
            const auto it = std::ranges::find(screens_, screen.tv, &Screen::tv);
            if (it == screens_.end()) screens_.push_back(screen);
            else if (screen.home) it->home = true;
        }
        std::erase_if(screens_, [](const Screen& screen) { return !ENTITY::DOES_ENTITY_EXIST(screen.tv); });
        nearby_ = false;
        for (auto& screen : screens_) {
            if (screen.home) {
                if (screen.tv == target_) close();
                screen.enabled = false;
                continue;
            }
            const bool nearby = screen.tv != target_ && game::distance(player, ENTITY::GET_ENTITY_COORDS(screen.tv, TRUE)) <= kReach + 2;
            if (nearby != screen.enabled) enable(screen, nearby);
            nearby_ |= nearby;
        }
    }

    static std::string label(int hash, const char* fallback) {
        char text[256]{};
        return textLabelGet(uint32_t(hash), text, sizeof text) > 0 ? text : fallback;
    }

    static std::string format(int hash, const char* fallback, std::string value) {
        auto text = label(hash, fallback);
        std::replace(value.begin(), value.end(), '~', '-');
        const auto pos = text.find("~1~");
        if (pos != std::string::npos) text.replace(pos, 3, value);
        return text;
    }

    int add(uint32_t id, const std::string& name, const std::string& title) const {
        const int option = vh::invoke<int>(0xA484B343073ABC02ull, prompt_, id);
        if (!option) return 0;
        for (uint32_t modifier : {0x0176E28Bu, 0x64BC5360u, 0xC1F3CFA4u, 0xF9B887A1u})
            vh::invoke<void>(0x48226A6B6C29437Cull, option, modifier);
        vh::invoke<void>(0x1E2183CFA8476A5Bull, option);
        Remote::label(option, name, title);
        return option;
    }

    void removePrompt() {
        if (!prompt_) return;
        theRemote.bind({});
        vh::invoke<void>(0xD00BBC05BA38C563ull, std::exchange(prompt_, 0));
    }

    static inline std::mutex mutex_;
    static inline std::vector<Screen> pending_;
    std::vector<Screen> screens_;
    uint64_t nextCheck_ = 0, nextRay_ = 0;
    Entity target_{};
    Vector3 at_{}, started_{};
    int context_ = 0, prompt_ = 0, camera_ = 0, volume_ = 0;
    bool nearby_ = false, on_ = false, viewing_ = false;
    std::string channel_;
};

}  // namespace remote
