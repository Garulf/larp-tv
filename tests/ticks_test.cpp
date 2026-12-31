#include "../src/glow.h"
#include "../src/ticks.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace ticks;

struct Wire {
    std::vector<uint8_t> bytes;
    size_t at = 0;

    void message(char kind, uint32_t generation, const std::vector<uint8_t>& content) {
        const Header header{{kind, 0, 0, 0}, generation, uint32_t(content.size())};
        const auto* raw = reinterpret_cast<const uint8_t*>(&header);
        bytes.insert(bytes.end(), raw, raw + sizeof header);
        bytes.insert(bytes.end(), content.begin(), content.end());
    }
    void tick(uint32_t generation, uint8_t value) {
        message('T', generation, std::vector<uint8_t>(kSoundBytes + kPictureBytes, value));
    }
    bool read(void* out, size_t size) {
        if (at + size > bytes.size()) return false;
        std::memcpy(out, bytes.data() + at, size);
        at += size;
        return true;
    }
};

static bool receiveOne(Queue& queue, Wire& wire, std::string* heard = nullptr) {
    return receive(queue, [&](void* out, size_t size) { return wire.read(out, size); },
                   [&](char kind, uint32_t, std::string text) { if (heard) *heard = kind + text; });
}

static void ticksArriveInOrderAndOldOnesAreSkipped() {
    Queue queue(4);
    queue.retune(2);
    Wire wire;
    wire.tick(1, 9);
    wire.message('S', 2, {'h', 'i'});
    wire.tick(2, 5);
    wire.tick(2, 6);
    std::string heard;
    for (int i = 0; i < 4; ++i) CHECK(receiveOne(queue, wire, &heard));
    CHECK(heard == "Shi");
    CHECK(queue.size() == 2);
    const TickPtr first = queue.pop();
    CHECK(first->picture.back() == 5 && first->sound[0] == 0x0505 && first->number == 0);
    const TickPtr second = queue.pop();
    CHECK(second->picture.front() == 6 && second->number == 1);
    CHECK(!queue.pop());
    CHECK(!receiveOne(queue, wire));
    queue.retune(3);
    queue.push(queue.empty(3));
    CHECK(queue.pop()->number == 0);
}

static void aSlotReusesItsPictureAcrossChannels() {
    Queue queue(1);
    auto first = queue.empty(0);
    CHECK(first->picture.size() == kPictureBytes);
    auto* pixels = first->picture.data();
    queue.push(std::move(first));
    queue.retune(1);
    auto next = queue.empty(1);
    CHECK(next->generation == 1 && next->picture.data() == pixels);
}

static void brokenMessagesEndTheConnection() {
    Queue queue(1);
    Wire wire;
    wire.message('T', 0, {1, 2, 3});
    CHECK(!receiveOne(queue, wire));
    Wire cut;
    cut.tick(0, 1);
    cut.bytes.pop_back();
    CHECK(!receiveOne(queue, cut));
    CHECK(queue.empty(0));
}

static void aFullQueueWaitsUntilATickIsLetGo() {
    Queue queue(1);
    queue.push(queue.empty(0));
    TickPtr held = queue.pop();
    std::thread viewer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        held.reset();
    });
    CHECK(queue.empty(0));
    viewer.join();
}

static void flippingOrClosingWakesTheReader() {
    Queue queue(1);
    auto out = queue.empty(0);
    std::thread flip([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        queue.retune(1);
    });
    CHECK(!queue.empty(0));
    flip.join();
    queue.push(std::move(out));
    CHECK(queue.size() == 0);
    auto again = queue.empty(1);
    CHECK(again);
    queue.close();
    CHECK(!queue.empty(1));
}

static void aTickMayOutliveTheQueue() {
    TickPtr shown;
    {
        Queue queue(2);
        queue.push(queue.empty(0));
        shown = queue.pop();
    }
    shown->picture[0] = 1;
}

static void channelsAreRead() {
    const auto channels = parseChannels("u1\tOne\nbroken\nu2\tTwo words");
    CHECK(channels.size() == 2 && channels[0].url == "u1" && channels[1].name == "Two words");
    CHECK(parseChannels("").empty());

    const std::vector<Channel> both{{"https://www.youtube.com/@a", "A"}, {"plex show: B", "B"}};
    CHECK(only(true, both).size() == 1 && only(true, both)[0].name == "B");
    CHECK(only(false, both).size() == 1 && only(false, both)[0].name == "A");
}

static void picturesGlow() {
    CHECK(Glow::toHalf(0) == 0 && Glow::toHalf(1) == 0x3C00 && Glow::toHalf(0.5f) == 0x3800);
    CHECK(Glow::toHalf(3) == 0x4200 && Glow::toHalf(1.99999f) == 0x4000);
    CHECK(Glow(1).pixel(255, 0, 255) == 0x3C003C0000003C00);
    CHECK(Glow(3).pixel(0, 255, 0) == 0x3C00000042000000);
    const uint8_t rgba[] = {255, 0, 0, 255, 0, 0, 255, 255};
    uint64_t out[2];
    Glow(1).light(rgba, out, 2);
    CHECK(out[0] == 0x3C00000000003C00 && out[1] == 0x3C003C0000000000);
}

int main() {
    ticksArriveInOrderAndOldOnesAreSkipped();
    aSlotReusesItsPictureAcrossChannels();
    brokenMessagesEndTheConnection();
    aFullQueueWaitsUntilATickIsLetGo();
    flippingOrClosingWakesTheReader();
    aTickMayOutliveTheQueue();
    channelsAreRead();
    picturesGlow();
    std::puts("ticks: 8 tests passed");
}
