#include "../src/feed.h"
#include <cstdio>
#include <cstdlib>
#include <numeric>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace ticks;

constexpr uint32_t kTickFrames = kSamples / 2;

// Ticks 1, 2, ... whose sound is their number left and minus their number right.
static void send(Queue& queue, int first, int count, uint32_t generation = 0) {
    for (int n = first; n < first + count; ++n) {
        auto tick = queue.empty(generation);
        CHECK(tick);
        for (size_t i = 0; i < kSamples; i += 2) tick->sound[i] = int16_t(n * 100), tick->sound[i + 1] = int16_t(-n * 100);
        queue.push(std::move(tick));
    }
}

static int numberOf(const TickPtr& tick) { return tick ? tick->sound[0] / 100 : 0; }

static std::vector<int16_t> take(Feed& feed, uint32_t frames, uint32_t rate = kSampleRate, uint32_t channels = 2, float gain = 1) {
    std::vector<int16_t> out(size_t(frames) * channels, 77);
    feed.fill(out.data(), frames, rate, channels, gain);
    return out;
}
static bool isSilent(const std::vector<int16_t>& sound) {
    return std::all_of(sound.begin(), sound.end(), [](int16_t s) { return s == 0; });
}

static void waitsUntilThereIsEnough() {
    Queue queue(12);
    Feed feed(queue);
    CHECK(isSilent(take(feed, 1000)));
    send(queue, 1, Feed::kStart - 1);
    CHECK(isSilent(take(feed, 1000)));
    CHECK(!feed.heard(0));
    send(queue, Feed::kStart, 1);
    CHECK(take(feed, 1000)[0] == 100);
}

static void keepsTheSoundWhole() {
    Queue queue(12);
    Feed feed(queue);
    send(queue, 1, 8);
    std::vector<int16_t> all;
    for (uint32_t frames : {1u, 3000u, 1599u, 1600u, 17u, 6583u}) {
        const auto part = take(feed, frames);
        all.insert(all.end(), part.begin(), part.end());
    }
    CHECK(all.size() == 8 * kSamples);
    for (size_t i = 0; i < all.size(); ++i) CHECK(all[i] == int(i / kSamples + 1) * (i % 2 ? -100 : 100));
    CHECK(feed.gaps() == 0);
    CHECK(isSilent(take(feed, 10)));
    CHECK(feed.gaps() == 1);
    CHECK(isSilent(take(feed, 10)));
    CHECK(feed.gaps() == 1);
}

static void saysWhatIsHeard() {
    Queue queue(12);
    Feed feed(queue);
    take(feed, 5000);  // silence from before the channel began
    send(queue, 1, 6);
    take(feed, 3 * kTickFrames);
    CHECK(!feed.heard(3 * kTickFrames + 1));
    CHECK(numberOf(feed.heard(3 * kTickFrames)) == 1);
    CHECK(numberOf(feed.heard(2 * kTickFrames)) == 2);
    CHECK(numberOf(feed.heard(kTickFrames + 1)) == 2);
    CHECK(numberOf(feed.heard(0)) == 3);
    CHECK(numberOf(feed.heard(0)) == 3);
    take(feed, 3 * kTickFrames);
    CHECK(numberOf(feed.heard(kTickFrames)) == 6);
    take(feed, 9000);  // nothing left: the last picture stays
    CHECK(numberOf(feed.heard(0)) == 6);
}

static void aNewChannelStartsClean() {
    Queue queue(12);
    Feed feed(queue);
    send(queue, 1, 6);
    take(feed, 2000);
    queue.retune(1);
    CHECK(isSilent(take(feed, 100)));
    CHECK(!feed.heard(0));
    send(queue, 40, Feed::kStart, 1);
    CHECK(take(feed, 100)[0] == 4000);
    CHECK(numberOf(feed.heard(0)) == 40);
    CHECK(!feed.heard(150));
}

static void remembersWhatItGave() {
    Queue queue(12);
    Feed feed(queue);
    std::vector<int16_t> last(2000, 77);
    feed.repeat(last.data(), 1000, 2);
    CHECK(isSilent(last));
    send(queue, 1, 6);
    take(feed, 2 * kTickFrames + 400);
    feed.repeat(last.data(), 1000, 2);
    CHECK(last[0] == 200 && last[2 * 599] == 200 && last[2 * 600] == 300 && last[1999] == -300);
    std::vector<int16_t> more(2 * (Feed::kRemembered + 10), 77);
    feed.repeat(more.data(), Feed::kRemembered + 10, 2);
    CHECK(more[0] == 0 && more[more.size() - 2] == 300);
    queue.retune(1);
    feed.repeat(last.data(), 1000, 2);
    CHECK(isSilent(last));
}

static void silenceReplacesHistoryAcrossWrap() {
    Queue queue(8);
    Feed feed(queue);
    constexpr uint32_t played = Feed::kStart * kTickFrames;
    take(feed, Feed::kRemembered - 4);
    send(queue, 1, Feed::kStart);
    take(feed, played - 1);
    const auto partial = take(feed, 5, kSampleRate, 4);
    CHECK(partial[0] == 400 && partial[1] == -400);
    CHECK(std::all_of(partial.begin() + 2, partial.end(), [](int16_t s) { return s == 0; }));
    std::vector<int16_t> replay(10);
    feed.repeat(replay.data(), 5, 2);
    CHECK(replay[0] == 400 && replay[1] == -400 && replay[2] == 0 && replay[9] == 0);
    take(feed, Feed::kRemembered - played - 4);
    CHECK(isSilent(take(feed, 8)));
    replay.resize(16);
    feed.repeat(replay.data(), 8, 2);
    CHECK(isSilent(replay) && feed.gaps() == 1);

    send(queue, 5, Feed::kStart);
    CHECK(take(feed, 10)[0] == 500);
    CHECK(numberOf(feed.heard(11)) == 4 && numberOf(feed.heard(10)) == 5);
    take(feed, played + Feed::kRemembered + 1);
    replay.resize(2 * Feed::kRemembered);
    feed.repeat(replay.data(), Feed::kRemembered, 2);
    CHECK(isSilent(replay) && feed.gaps() == 2);
}

static void suitsOtherFormats() {
    Queue queue(12);
    Feed feed(queue);
    send(queue, 1, 6);
    const auto mono = take(feed, 100, kSampleRate, 1);
    CHECK(mono[0] == 0 && mono[99] == 0);  // left and right cancel out
    Queue other(12);
    Feed slower(other);
    for (int n = 0; n < 6; ++n) {
        auto tick = other.empty(0);
        for (uint32_t i = 0; i < kTickFrames; ++i) tick->sound[2 * i] = tick->sound[2 * i + 1] = int16_t(n * kTickFrames + i);
        other.push(std::move(tick));
    }
    const auto half = take(slower, 4000, kSampleRate / 2);
    for (int i = 0; i < 4000; ++i) CHECK(half[2 * i] == 2 * i && half[2 * i + 1] == 2 * i);
    CHECK(slower.heard(0)->sound[0] == 4 * int(kTickFrames));
    CHECK(slower.heard(1)->sound[0] == 4 * int(kTickFrames));
}

static void volumeGlides() {
    Queue queue(12);
    Feed feed(queue);
    for (int n = 0; n < 6; ++n) {
        auto tick = queue.empty(0);
        tick->sound.fill(10000);
        queue.push(std::move(tick));
    }
    take(feed, 1000);
    const auto down = take(feed, 1000, kSampleRate, 2, 0.5f);
    CHECK(down[0] > 9900 && down[1998] >= 5000 && down[1998] < 5100);
    for (int i = 1; i < 1000; ++i) CHECK(down[2 * i] <= down[2 * i - 2]);
    CHECK(take(feed, 10, kSampleRate, 2, 0.5f)[0] == 5000);
}

static void playsToNobody() {
    Queue queue(40);
    Feed feed(queue);
    Quiet quiet;
    send(queue, 1, 40);
    quiet.begin(1000);
    for (uint64_t now = 1000; now <= 1000 + Quiet::kWait; now += 10) quiet.play(feed, now);
    CHECK(!quiet.plays() && !feed.heard(0));
    for (uint64_t now = 1000 + Quiet::kWait; now <= 2000 + Quiet::kWait; now += 10) quiet.play(feed, now);
    CHECK(quiet.plays() && numberOf(feed.heard(0)) == 30);
    quiet.play(feed, 60000);  // after a pause it goes on, and doesn't catch up
    CHECK(numberOf(feed.heard(0)) == 33);
    quiet.begin(60000);
    CHECK(!quiet.plays());
}

int main() {
    waitsUntilThereIsEnough();
    keepsTheSoundWhole();
    saysWhatIsHeard();
    aNewChannelStartsClean();
    remembersWhatItGave();
    silenceReplacesHistoryAcrossWrap();
    suitsOtherFormats();
    volumeGlides();
    playsToNobody();
    std::puts("feed: ok");
}
