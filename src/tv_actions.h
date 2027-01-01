// The action slots in the game's TV control context.
#pragma once
#include <cstdint>

namespace remote {

constexpr uint32_t kWatchOption = 0x5EE9D539, kPowerOption = 0xE3F63A64, kVolumeOption = 0x10E20AB0, kChannelsOption = 0xBA161076;
enum class Action { None, Watch, Power, Louder, Quieter, Previous, Next };

struct Actions {
    int watch = 0, power = 0, volume = 0, channels = 0;

    Action used(int handle, uint32_t slot, int way) const {
        if (!handle) return Action::None;
        if (handle == watch && slot == kWatchOption) return Action::Watch;
        if (handle == power && slot == kPowerOption) return Action::Power;
        if (handle == volume && slot == kVolumeOption) return way > 0 ? Action::Quieter : Action::Louder;
        if (handle == channels && slot == kChannelsOption) return way > 0 ? Action::Next : Action::Previous;
        return Action::None;
    }
};

}  // namespace remote
