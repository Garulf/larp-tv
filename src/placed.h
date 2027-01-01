// TVs the player put somewhere. They are kept in larp-tv.ini and stand there again in the next session.
#pragma once
#include "world.h"
#include "tv_focus.h"

class PlacedTvs {
public:
    void load() {
        for (int i = 0; i < kMost; ++i) {
            char text[128] = {};
            Placed tv;
            if (configGetString("tvs", key(i).c_str(), "", text, sizeof text) > 0 &&
                sscanf(text, "%f %f %f %f", &tv.at.x, &tv.at.y, &tv.at.z, &tv.heading) == 4)
                tvs_.push_back(tv);
        }
        game::log("%zu placed TVs", tvs_.size());
    }

    // Creating one waits some frames, so only from the script's own loop.
    void update(const Vector3& player) {
        if (GetTickCount64() < nextLook_) return;
        nextLook_ = GetTickCount64() + 1000;
        for (Placed& tv : tvs_) {
            const float away = game::distance(tv.at, player);
            if (tv.stands && !ENTITY::DOES_ENTITY_EXIST(tv.object)) tv.stands = false;
            if (tv.stands && away > kGone) take(tv);
            if (!tv.stands && away < kStands) stand(tv);
        }
    }

    bool place(Vector3& at) {
        if (tvs_.size() >= kMost) return false;
        const Vector3 eye = world::playersEye(), way = world::playersLook(), player = world::player();
        Placed tv;
        tv.at = spot(eye, way, player);
        tv.heading = std::atan2(-(tv.at.x - player.x), tv.at.y - player.y);  // its back to the far side, its screen to the player
        if (!stand(tv)) return false;
        tvs_.push_back(tv);
        save();
        at = tv.at;
        return true;
    }

    bool isOneOfOurs(const Vector3& at) const { return find(at) < tvs_.size(); }

    void remove(const Vector3& at) {
        const size_t i = find(at);
        if (i >= tvs_.size()) return;
        take(tvs_[i]);
        tvs_.erase(tvs_.begin() + i);
        save();
    }

    void takeAll() {
        for (Placed& tv : tvs_) take(tv);
    }

private:
    static constexpr int kMost = 16;
    static constexpr float kStands = 80, kGone = 120;

    struct Placed {
        Vector3 at{};
        float heading = 0;
        ::Object object{};
        bool stands = false;
    };

    static std::string key(int i) { return "tv" + std::to_string(i + 1); }

    static bool ray(const Vector3& from, const Vector3& to, VhRayHit& hit) {
        return raycast(&from, &to, VH_RAY_ALL, PLAYER::PLAYER_PED_ID(), VH_RAY_GLASS_STOPS, &hit) == 1;
    }

    // On the surface the player looks at, or else on the floor below that point.
    static Vector3 spot(const Vector3& eye, const Vector3& way, const Vector3& player) {
        const float reach = game::distance(eye, player) + 4.0f;
        VhRayHit hit{};
        Vector3 at = world::along(eye, way, reach);
        if (ray(eye, at, hit)) {
            if (hit.normal.z > 0.7f) return hit.pos;
            at = world::along(hit.pos, hit.normal, 0.25f);
        }
        Vector3 floor = at;
        floor.z -= 6.0f;
        if (ray(at, floor, hit)) return hit.pos;
        at.z = player.z - 1.0f;
        return at;
    }

    static bool stand(Placed& tv) {
        if (!spawnObject(game::kSafehouseTv, tv.at, &tv.object)) {
            game::log("the game placed no TV at %.1f %.1f %.1f", tv.at.x, tv.at.y, tv.at.z);
            return false;
        }
        ENTITY::FREEZE_ENTITY_POSITION(tv.object, TRUE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(tv.object, tv.at, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_HEADING(tv.object, tv.heading);
        tv.stands = true;
        remote::TvFocus::placed(tv.object);
        return true;
    }

    static void take(Placed& tv) {
        if (tv.stands && ENTITY::DOES_ENTITY_EXIST(tv.object)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&tv.object));
        tv.stands = false;
    }

    size_t find(const Vector3& at) const {
        size_t i = 0;
        while (i < tvs_.size() && game::distance(tvs_[i].at, at) > 0.5f) ++i;
        return i;
    }

    void save() const {
        for (int i = 0; i < kMost; ++i) {
            char text[128];
            if (size_t(i) < tvs_.size())
                snprintf(text, sizeof text, "%.3f %.3f %.3f %.4f", tvs_[i].at.x, tvs_[i].at.y, tvs_[i].at.z, tvs_[i].heading);
            configSet("tvs", key(i).c_str(), size_t(i) < tvs_.size() ? text : nullptr);
        }
    }

    std::vector<Placed> tvs_;
    uint64_t nextLook_ = 0;
};
