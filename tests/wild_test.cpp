#include "../src/wild.h"
#include <cstdio>
#include <cstdlib>
#include <set>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

static const std::vector<ticks::Channel> kChannels{{"a", "A"}, {"b", "B"}, {"c", "C"}};

static std::vector<uint64_t> tvs(uint64_t count) {
    std::vector<uint64_t> all;
    for (uint64_t tv = 1; tv <= count; ++tv) all.push_back(tv);
    return all;
}

static void sharesThemOut() {
    WildTvs wild(50, 1);
    wild.see(tvs(1000), kChannels);
    std::map<std::string, int> count;
    for (const uint64_t tv : tvs(1000)) ++count[wild.channelOf(tv)];
    CHECK(count.size() == 4 && count[""] > 400 && count[""] < 600);
    for (const auto& channel : kChannels) CHECK(count[channel.url] > 100);

    WildTvs none(0, 1), all(100, 1);
    none.see(tvs(100), kChannels);
    all.see(tvs(100), kChannels);
    for (const uint64_t tv : tvs(100)) CHECK(none.channelOf(tv).empty() && !all.channelOf(tv).empty());
}

static void keepsTheirChannel() {
    WildTvs wild(100, 1);
    wild.see({7}, {});  // the helper has not told the channels yet
    CHECK(wild.channelOf(7).empty());
    wild.see({7}, kChannels);
    const std::string first = wild.channelOf(7);
    CHECK(!first.empty());
    for (int i = 0; i < 20; ++i) wild.see({7, 8}, kChannels);
    CHECK(wild.channelOf(7) == first);

    wild.giveBack(7);
    wild.see({7, 8}, kChannels);
    CHECK(wild.channelOf(7).empty() && !wild.channelOf(8).empty());
    wild.see({8}, kChannels);
    wild.see({7, 8}, kChannels);  // switched on anew
    CHECK(!wild.channelOf(7).empty());
}

int main() {
    sharesThemOut();
    keepsTheirChannel();
    std::puts("wild: ok");
}
