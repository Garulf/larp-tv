// Where a press of the game's own channel buttons leads. The YouTube channels come after the game's last one, and then its first one again.
#pragma once

namespace dial {

enum class Builtin { First, Between, Last };  // which of the game's channels its TV script is on, seen or not
constexpr int kBuiltin = -1;

struct Step {
    int youtube;     // the YouTube channel to show, or kBuiltin
    bool gameMoves;  // the press goes on to the game's script
    bool operator==(const Step&) const = default;
};

// WAY is 1 for the next channel and -1 for the one before. YOUTUBE is the YouTube channel that shows now, or kBuiltin.
constexpr Step turn(int way, Builtin game, int youtube, int count) {
    const Builtin edge = way > 0 ? Builtin::Last : Builtin::First, across = way > 0 ? Builtin::First : Builtin::Last;
    if (youtube == kBuiltin) return count > 0 && game == edge ? Step{way > 0 ? 0 : count - 1, false} : Step{kBuiltin, true};
    const int next = youtube + way;
    return next >= 0 && next < count ? Step{next, false} : Step{kBuiltin, game != across};
}

}  // namespace dial
