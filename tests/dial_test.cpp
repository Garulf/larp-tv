#include "../src/tv_actions.h"
#include "../src/dial.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace dial;

// The TV as the player sees it: the game's three channels a, b and c, and our channels 0, 1, ...
struct Tv {
    int count;
    int game = 0, ours = kBuiltin;

    char press(int way) {
        const Builtin on = game == 0 ? Builtin::First : game == 2 ? Builtin::Last : Builtin::Between;
        const Step step = turn(way, on, ours, count);
        if (step.gameMoves) game = (game + way + 3) % 3;
        ours = step.ours;
        return ours == kBuiltin ? char('a' + game) : char('0' + ours);
    }
    std::string presses(const std::string& ways) {
        std::string seen;
        for (char way : ways) seen += press(way == '>' ? 1 : -1);
        return seen;
    }
};

static void channelsChangeWithTheListAndTheCast() {
    Lineup lineup;
    const Lineup::Channels channels{{"plex show: A", "A"}, {"video", "B"}};
    const auto first = lineup.update(channels, "", false);
    CHECK(first && first->size() == 1 && first->front().name == "A");
    CHECK(!lineup.update({}, "", false));
    CHECK(lineup.all().size() == 2);
    CHECK(lineup.update({}, "plex show: A", false)->size() == 1);
    CHECK(lineup.update({}, "video", false)->back().name == "B");
    CHECK(lineup.update({}, "video", true)->back().name == "YouTube");
    CHECK(!lineup.update({}, "video", true));
    CHECK(lineup.update(Lineup::Channels{}, "video", true)->size() == 1);
    CHECK(lineup.all().empty());
    CHECK(lineup.update({}, "", false)->empty());
    CHECK(lineup.update(channels, "", false)->size() == 1);
}

static void nativeButtonsBelongToTheirPrompt() {
    using namespace remote;
    const Actions actions{17, 18, 19, 20};
    CHECK(actions.used(17, kWatchOption, 0) == Action::Watch);
    CHECK(actions.used(18, kPowerOption, 0) == Action::Power);
    CHECK(actions.used(19, kVolumeOption, 1) == Action::Quieter);
    CHECK(actions.used(19, kVolumeOption, -1) == Action::Louder);
    CHECK(actions.used(20, kChannelsOption, 1) == Action::Next);
    CHECK(actions.used(20, kChannelsOption, -1) == Action::Previous);
    CHECK(actions.used(42, kChannelsOption, 1) == Action::None);
    CHECK(actions.used(20, kPowerOption, 1) == Action::None);
    CHECK(Actions{}.used(0, kPowerOption, 0) == Action::None);
    CHECK(Actions{}.used(18, kPowerOption, 1) == Action::None);
}

int main() {
    nativeButtonsBelongToTheirPrompt();
    channelsChangeWithTheListAndTheCast();
    Lineup lineup;
    CHECK(lineup.stepFrom("", 1).empty());
    lineup.update(Lineup::Channels{{"plex A", "A"}, {"youtube", "B"}, {"plex C", "C"}}, "", false);
    CHECK(lineup.stepFrom("", 1) == "plex A");
    CHECK(lineup.stepFrom("youtube", -1) == "plex C");
    CHECK(lineup.stepFrom("plex A", -1) == "plex C");
    CHECK(lineup.stepFrom("plex C", 1) == "plex A");
    CHECK(lineup.stepFrom("plex A", 1) == "plex C");
    CHECK(lineup.stepFrom("plex C", -1) == "plex A");
    lineup.update(Lineup::Channels{}, "youtube", true);
    CHECK(lineup.tv().empty());
    CHECK(Tv{2}.presses(">>>>>>>") == "bc01abc");
    CHECK(Tv{2}.presses("<<<<<<") == "10cba1");
    CHECK(Tv{1}.presses("<><><<") == "0a0a0c");
    CHECK(Tv{3}.presses("<<<><<") == "210" "10c");
    CHECK(Tv{0}.presses(">>>><<") == "bcabac");

    // On a TV that the game has off there is nothing to see but our channels.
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
