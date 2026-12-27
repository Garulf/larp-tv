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

static Now someChannels() {
    Now now;
    now.hasHelper = true;
    now.channels = {{"a", "A"}, {"b", "B"}, {"c", "C"}, {"d", "D"}};
    now.volume = 40;
    return now;
}

static Pages opened(const Now& now) {
    Pages pages({3, 2});
    pages.begin();
    pages.update(now);
    return pages;
}

static void listsChannels() {
    Now now = someChannels();
    Pages pages = opened(now);
    View view = pages.view();
    CHECK(view.words["CHANNEL_0"] == "A" && view.words["CHANNEL_1"] == "B" && view.words["CHANNEL_2"] == "C");
    CHECK(view.shown["channel2"] && !view.shown.contains("channel3") && !view.words.contains("CHANNEL_3"));  // no more than there is room for
    CHECK(view.words["NOW"] == "Ready to cast" && !view.shown["noted"] && view.shown["ready"]);

    now.channels.clear();
    pages.update(now);
    view = pages.view();
    CHECK(view.shown["noted"] && view.shown["ready"] && !view.shown["channel0"] && view.words["NOTE"].starts_with("No channels yet"));

    pages.update({});
    view = pages.view();
    CHECK(view.shown["noted"] && !view.shown["ready"] && view.words["NOTE"] == "The TV helper is not running");
}

static void opensAChannel() {
    const Now now = someChannels();
    Pages pages = opened(now);
    CHECK(pages.choose("CHANNEL_3").act == Act::None && pages.choose("VIDEO_0").act == Act::None);
    Choice choice = pages.choose("CHANNEL_1");
    CHECK(choice.act == Act::List && choice.channel == "b" && pages.channel() == "b");
    View view = pages.view();
    CHECK(view.words["HEADING"] == "B" && view.shown["notedvideos"] && view.words["NOTE_VIDEOS"] == "Loading..." && !view.shown["video0"]);

    pages.receive(parseListing("b\nv1\t10\tFirst\nv2\t70\tSecond\nv3\t30\tThird"));
    view = pages.view();
    CHECK(!view.shown["notedvideos"] && view.shown["video1"] && !view.shown.contains("video2"));
    CHECK(view.words["VIDEO_1"] == "Second" && view.words["VIDEO_1_DETAIL"] == "1:10");
    choice = pages.choose("VIDEO_1");
    CHECK(choice.act == Act::Cast && choice.channel == "b" && choice.video.url == "v2" && choice.video.title == "Second" && choice.video.seconds == 70);
}

static void marksWhatIsLive() {
    Now now = someChannels();
    Pages pages = opened(now);
    pages.choose("CHANNEL_0");
    pages.receive(parseListing("a\nv1\t0\tRadio"));
    CHECK(pages.view().words["VIDEO_0_DETAIL"] == "LIVE" && pages.choose("VIDEO_0").act == Act::Cast);

    now.casting = Casting{"v1", "Radio", "A", 0, 25, false, false};
    pages.update(now);
    View view = pages.view();
    CHECK(view.shown["casting"] && !view.shown["timed"] && view.words["NOW_POSITION"] == "LIVE" && view.levels["position"] == 0);
}

static void asksAgainAfterAProblem() {
    const Now now = someChannels();
    Pages pages = opened(now);
    pages.choose("CHANNEL_0");
    pages.receive(parseListing("a\n!no answer"));
    CHECK(pages.view().words["NOTE_VIDEOS"] == "no answer");
    pages.choose("CHANNEL_0");
    CHECK(pages.view().words["NOTE_VIDEOS"] == "Loading...");
}

static void showsThePlayer() {
    Now now = someChannels();
    Pages pages = opened(now);
    CHECK(pages.view().words["NOW_HEADING"] == "Ready to cast" && !pages.view().shown["casting"] && pages.choose("MAIN").act == Act::None);

    pages.choose("CHANNEL_0");
    pages.receive(parseListing("a\nv1\t100\tFirst"));
    now.casting = Casting{"v1", "First", "A", 100, 25, true, false};
    pages.update(now);
    View view = pages.view();
    CHECK(view.shown["casting"] && view.shown["timed"] && view.levels["volume"] == 0.4f && view.levels["position"] == 0.25f && view.words["NOW_POSITION"] == "0:25" && view.words["NOW_LENGTH"] == "1:40");
    CHECK(view.words["NOW_DETAIL"] == "Paused on TV" && view.shown["video0on"]);

    for (const auto& [word, act] : {std::pair{"JUMP_BACK", Act::JumpBack}, {"MAIN", Act::PauseOrPlay}, {"JUMP_ON", Act::JumpOn}, {"STOP", Act::Off}, {"QUIETER", Act::Quieter}, {"LOUDER", Act::Louder}})
        CHECK(pages.choose(word).act == act);
}

static void linksARealPhone() {
    Now now = someChannels();
    Pages pages = opened(now);
    CHECK(pages.choose("LINK").act == Act::Code && pages.onLink());
    View view = pages.view();
    CHECK(view.shown["linking"] && !view.shown["player"] && view.words["CODE"] == "Asking YouTube...");
    now.app = {"Pixel", "123456789012", ""};
    pages.update(now);
    view = pages.view();
    CHECK(view.words["CODE"] == "123 456 789 012" && view.words["LINKED"] == "Linked now: Pixel" && view.words["LINK_DETAIL"] == "Linked: Pixel");
    CHECK(pages.choose("STOP").act == Act::None && pages.onLink());  // the player's buttons are not to be seen
    pages.choose("CHANNEL_0");
    CHECK(!pages.onLink() && pages.view().shown["player"]);
}

int main() {
    readsListings();
    readsHowTheAppIsLinked();
    listsChannels();
    opensAChannel();
    marksWhatIsLive();
    asksAgainAfterAProblem();
    showsThePlayer();
    linksARealPhone();
}
