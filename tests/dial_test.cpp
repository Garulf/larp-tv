#include "../src/dial.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace dial;

// The TV as the player sees it: the game's three channels a, b and c, and the YouTube channels 0, 1, ...
struct Tv {
    int count;
    int game = 0, youtube = kBuiltin;

    char press(int way) {
        const Builtin on = game == 0 ? Builtin::First : game == 2 ? Builtin::Last : Builtin::Between;
        const Step step = turn(way, on, youtube, count);
        if (step.gameMoves) game = (game + way + 3) % 3;
        youtube = step.youtube;
        return youtube == kBuiltin ? char('a' + game) : char('0' + youtube);
    }
    std::string presses(const std::string& ways) {
        std::string seen;
        for (char way : ways) seen += press(way == '>' ? 1 : -1);
        return seen;
    }
};

int main() {
    CHECK(Tv{2}.presses(">>>>>>>") == "bc01abc");
    CHECK(Tv{2}.presses("<<<<<<") == "10cba1");
    CHECK(Tv{1}.presses("<><><<") == "0a0a0c");
    CHECK(Tv{3}.presses("<<<><<") == "210" "10c");
    CHECK(Tv{0}.presses(">>>><<") == "bcabac");

    // On a TV that the game has off there is nothing to see but the YouTube channels.
    CHECK((turn(1, Builtin::None, 2, 3) == Step{0, false}));
    CHECK((turn(1, Builtin::None, 0, 3) == Step{1, false}));
    CHECK((turn(-1, Builtin::None, 0, 3) == Step{2, false}));
    CHECK((turn(1, Builtin::None, 0, 1) == Step{0, false}));

    // From anywhere, turning back undoes a turn, and a full round of either way shows every channel once.
    for (int count = 0; count < 5; ++count)
        for (int start = 0; start < 3 + count; ++start)
            for (const char* way : {"<", ">"}) {
                Tv tv{count};
                char at = 'a';
                for (int i = 0; i < start; ++i) at = tv.press(1);
                Tv there = tv;
                there.press(*way == '>' ? 1 : -1);
                CHECK(there.press(*way == '>' ? -1 : 1) == at);
                std::string round;
                for (int i = 0; i < 3 + count; ++i) round += tv.presses(way);
                CHECK(round.back() == at);
                std::sort(round.begin(), round.end());
                CHECK(std::unique(round.begin(), round.end()) == round.end());
            }
    std::puts("dial: ok");
}
