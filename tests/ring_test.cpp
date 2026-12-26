#include "../src/ring.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

static void keepsTheOldest() {
    ring::Reader reader{90, 70, 80, 0};
    ring::shorten(reader, 100, 30);
    CHECK(reader.waiting == 30 && reader.reads == 90 && reader.writes == 20);
    ring::shorten(reader, 100, 40);
    CHECK(reader.waiting == 30 && reader.writes == 20);
}

static void replacesWhatWaitsAndNothingElse() {
    std::vector<uint8_t> data(100, 1), from(30, 2);
    from.back() = 3;
    ring::replace(data.data(), {90, 20, 30, 0}, 100, from.data());
    for (size_t i = 0; i < data.size(); ++i) CHECK(data[i] == (i >= 90 || i < 19 ? 2 : i == 19 ? 3 : 1));
    ring::replace(data.data(), {40, 40, 0, 0}, 100, from.data());
    CHECK(data[40] == 1);
}

static void leavesABrokenRingAlone() {
    std::vector<uint8_t> data(100, 1), from(300, 2);
    ring::replace(data.data(), {100, 0, 10, 0}, 100, from.data());
    ring::replace(data.data(), {0, 0, 101, 0}, 100, from.data());
    for (uint8_t byte : data) CHECK(byte == 1);
}

int main() {
    keepsTheOldest();
    replacesWhatWaitsAndNothingElse();
    leavesABrokenRingAlone();
    std::puts("ring: ok");
}
