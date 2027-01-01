// Where a press of the game's own channel buttons leads. Our channels come after the game's last one, and then its first one again.
#pragma once
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include "ticks.h"

namespace dial {

class Lineup {
public:
    using Channels = std::vector<ticks::Channel>;

    const Channels& all() const { return all_; }
    const Channels& tv() const { return tv_; }

    std::string stepFrom(const std::string& current, int way) const {
        if (tv_.empty()) return {};
        auto at = std::ranges::find(tv_, current, &ticks::Channel::url);
        if (way < 0) return at == tv_.begin() ? tv_.back().url : std::prev(at)->url;
        return at == tv_.end() || ++at == tv_.end() ? tv_.front().url : at->url;
    }

    // The remote also needs the current channel when it came from the phone or a TV the game switched on.
    std::optional<Channels> update(std::optional<Channels> received, const std::string& playing, bool casting) {
        if (!received && playing == playing_ && casting == casting_) return std::nullopt;
        if (received) {
            all_ = std::move(*received);
            tv_ = ticks::only(true, all_);
        }
        playing_ = playing;
        casting_ = casting;
        auto channels = tv_;
        if (!playing.empty() && std::ranges::find(channels, playing, &ticks::Channel::url) == channels.end()) {
            const auto found = std::ranges::find(all_, playing, &ticks::Channel::url);
            channels.push_back({playing, casting ? "YouTube" : found == all_.end() ? "" : found->name});
        }
        return channels;
    }

private:
    Channels all_, tv_;
    std::string playing_;
    bool casting_ = false;
};

enum class Builtin { None, First, Between, Last };  // which of the game's channels its TV script is on, seen or not; None when it has the TV off
constexpr int kBuiltin = -1;

struct Step {
    int ours;        // our channel to show, or kBuiltin
    bool gameMoves;  // the press goes on to the game's script
    bool operator==(const Step&) const = default;
};

// WAY is 1 for the next channel and -1 for the one before. OURS is our channel that shows now, or kBuiltin.
constexpr Step turn(int way, Builtin game, int ours, int count) {
    const Builtin edge = way > 0 ? Builtin::Last : Builtin::First, across = way > 0 ? Builtin::First : Builtin::Last;
    if (ours == kBuiltin) return count > 0 && game == edge ? Step{way > 0 ? 0 : count - 1, false} : Step{kBuiltin, true};
    if (game == Builtin::None) return {(ours + way + count) % count, false};
    const int next = ours + way;
    return next >= 0 && next < count ? Step{next, false} : Step{kBuiltin, game != across};
}

}  // namespace dial
