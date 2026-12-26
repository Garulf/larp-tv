#include "../src/phone_pages.h"
#include <cstdio>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace phone;

static void readsListings() {
    const Listing listing = parseListing("plex show: A\n/library/1\t61\tOne\ttabbed\nhttps://x\t3723\tTwo");
    CHECK(listing.channel == "plex show: A" && listing.problem.empty() && listing.videos.size() == 2);
    CHECK(listing.videos[0].url == "/library/1" && listing.videos[0].title == "One\ttabbed" && listing.videos[0].seconds == 61);
    CHECK(parseListing("a\n!no such show").problem == "no such show");
    CHECK(parseListing("a").videos.empty() && parseListing("").channel.empty());
    CHECK(length(61) == "1:01" && length(3723) == "1:02:03" && length(5) == "0:05");
}

static void readsHowTheAppIsLinked() {
    CHECK(parseAppLink("") == AppLink{});
    CHECK((parseAppLink("Pixel\n123456789012") == AppLink{"Pixel", "123456789012", ""}));
    CHECK((parseAppLink("\n!no answer") == AppLink{"", "", "no answer"}));
    CHECK(grouped("123456789012") == "123 456 789 012" && grouped("").empty());
}

static void goesInAndOut() {
    Pages pages;
    Now now{{{"a", "A"}, {"b", "B"}, {"c", "C"}}, "", "", {}, {}};
    const auto press = [&](Press what) {
        const Choice choice = pages.press(what);
        pages.update(now, 2);
        return choice;
    };
    pages.update(now, 2);
    CHECK(pages.rows().size() == 4 && !pages.inChannel());
    press(Press::Down);
    Choice choice = press(Press::Select);
    CHECK(choice.act == Act::List && choice.channel == "b" && pages.isLoading() && pages.title() == "B" && pages.rows().size() == 1);
    CHECK(press(Press::Select).act == Act::Watch);
    pages.receive(parseListing("b\nv1\t10\tFirst\nv2\t20\tSecond"));
    now.watching = "b", now.title = "Second";
    pages.update(now, 2);
    CHECK(!pages.isLoading() && pages.rows().size() == 3 && !pages.rows()[0].isOn && !pages.rows()[1].isOn && pages.rows()[2].isOn);
    press(Press::Up);  // from the first to the last
    CHECK(pages.selected() == 2 && pages.first() == 1);
    choice = press(Press::Select);
    CHECK(choice.act == Act::Cast && choice.channel == "b" && choice.video.url == "v2" && choice.video.title == "Second" && choice.video.seconds == 20);
    CHECK(press(Press::Back).act == Act::None && !pages.inChannel() && pages.selected() == 1);
    CHECK(pages.rows().size() == 6 && pages.rows()[1].isOn);
    press(Press::Up), press(Press::Up);
    CHECK(press(Press::Select).act == Act::Code && pages.onLink());
    CHECK(press(Press::Select).act == Act::None && pages.onLink());
    CHECK(press(Press::Back).act == Act::None && !pages.onLink());
    press(Press::Up);
    CHECK(press(Press::Select).act == Act::Off);
    press(Press::Up);
    CHECK(press(Press::Select).act == Act::Skip);
    now.watching.clear();
    pages.update(now, 2);
    CHECK(pages.rows().size() == 4 && pages.selected() == 3);
    CHECK(press(Press::Back).act == Act::Close);
}

static void tunesToPlexChannelsAtOnce() {
    Pages pages;
    const Now now{{{"plex show: House", "House"}}, "", "", {}, {}};
    pages.update(now, 5);
    const Choice choice = pages.press(Press::Select);
    CHECK(choice.act == Act::Watch && choice.channel == "plex show: House" && !pages.inChannel());
}

static void controlsWhatIsCast() {
    Pages pages;
    Now now{{{"a", "A"}}, "", "", Casting{"v2", "Second", "A", 20, 3, 70}, {}};
    const auto press = [&](Press what) {
        const Choice choice = pages.press(what);
        pages.update(now, 5);
        return choice;
    };
    pages.receive(parseListing("a\nv1\t10\tFirst\nv2\t20\tSecond"));
    pages.update(now, 5);
    CHECK(pages.rows().size() == 4 && !pages.rows()[0].isOn);
    press(Press::Select);
    CHECK(!pages.rows()[1].isOn && pages.rows()[2].isOn);
    pages.openControls();
    CHECK(pages.onControls() && !pages.isOnJump() && press(Press::Select).act == Act::PauseOrPlay);
    CHECK(press(Press::Up).act == Act::Louder && press(Press::Down).act == Act::Quieter);
    press(Press::Left), press(Press::Left);
    CHECK(press(Press::Select).act == Act::JumpBack && pages.isOnJump());
    press(Press::Right), press(Press::Right);
    CHECK(press(Press::Select).act == Act::JumpOn);
    press(Press::Right), press(Press::Right);
    CHECK(press(Press::Select).act == Act::Off);
    CHECK(press(Press::Back).act == Act::None && !pages.onControls() && pages.inChannel());
    press(Press::Back), press(Press::Down);
    CHECK(press(Press::Select).act == Act::None && pages.onControls() && pages.button() == 1);
    now.casting.reset();
    pages.update(now, 5);
    CHECK(!pages.onControls() && pages.rows().size() == 2);
}

static void asksAgainAfterAProblem() {
    Pages pages;
    const Now now{{{"a", "A"}}, "", "", {}, {}};
    pages.update(now, 5);
    pages.press(Press::Select);
    pages.receive(parseListing("a\n!Plex did not answer"));
    pages.update(now, 5);
    CHECK(pages.problem() == "Plex did not answer" && !pages.isLoading());
    pages.press(Press::Back);
    pages.update(now, 5);
    pages.press(Press::Select);
    CHECK(pages.isLoading() && pages.problem().empty());
    Pages none;
    none.update({}, 5);
    CHECK(none.press(Press::Select).act == Act::None && none.press(Press::Down).act == Act::None);
}

static void repeatsWhileHeld() {
    Repeater key, once;
    int presses = 0, single = 0;
    for (uint64_t now = 1000; now < 2000; now += 10) presses += key.press(true, now, true), single += once.press(true, now, false);
    CHECK(presses == 8 && single == 1);
    CHECK(!key.press(false, 2000, true) && key.press(true, 2010, true));
}

int main() {
    readsHowTheAppIsLinked();
    readsListings();
    goesInAndOut();
    tunesToPlexChannelsAtOnce();
    controlsWhatIsCast();
    asksAgainAfterAProblem();
    repeatsWhileHeld();
}
