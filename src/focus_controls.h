#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "../sdk/types.h"

namespace focus {

constexpr float kReach = 10;

// The TV's local Y axis points from its glass towards the back of its case.
inline float score(const Vector3& player, const Vector3& eye, const Vector3& look, const Vector3& middle,
                   const Vector3& back, float width) {
    const float dx = middle.x - player.x, dy = middle.y - player.y, dz = middle.z - player.z;
    if (dx * dx + dy * dy + dz * dz > kReach * kReach || dx * back.x + dy * back.y <= 0) return -1;
    const float x = middle.x - eye.x, y = middle.y - eye.y, z = middle.z - eye.z;
    const float ahead = x * look.x + y * look.y + z * look.z;
    if (ahead <= 0 || x * back.x + y * back.y <= 0) return -1;
    const float miss2 = std::max(0.0f, x * x + y * y + z * z - ahead * ahead);
    const float margin = 0.5f * width + 0.10f * ahead;
    if (miss2 > margin * margin || miss2 > 0.25f * ahead * ahead) return -1;
    // Prefer the screen nearest the crosshair. For two in line, prefer the nearer one.
    return miss2 / (ahead * ahead) + ahead * 0.0001f;
}

enum class Action { None, Power, Next, Previous, Louder, Quieter, Watch, Hide };

class Buttons {
public:
    static constexpr unsigned bit(Action key) { return 1u << unsigned(key); }

    Action pressed(uintptr_t target, unsigned down) {
        const unsigned fresh = target == target_ ? down & ~held_ : 0;
        target_ = target;
        held_ = down;
        for (Action key : {Action::Power, Action::Watch, Action::Hide, Action::Next, Action::Previous, Action::Louder, Action::Quieter})
            if (fresh & bit(key)) return key;
        return Action::None;
    }

private:
    uintptr_t target_ = 0;
    unsigned held_ = 0;
};

}  // namespace focus
