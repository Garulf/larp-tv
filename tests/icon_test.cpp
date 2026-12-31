#include "../src/icon.h"
#include "../src/rounded.h"
#include <array>
#include <cstdio>
#include <cstdlib>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace icon;

static int red(uint32_t pixel) { return int(pixel & 255); }
static int green(uint32_t pixel) { return int(pixel >> 8 & 255); }
static int seen(uint32_t pixel) { return int(pixel >> 24); }

static void checkCorners(int width, int height, float radius) {
    std::array<uint32_t, 384> input{}, output{};
    input.fill(0xAB123456);
    for (int y = 0; y < height; ++y) {
        rounded::copyRow(input.data(), output.data(), width, height, y, radius);
        for (int x = 0; x < width; ++x) {
            const uint32_t alpha = uint32_t(std::lround(rounded::inside(width, height, x, y, radius) * 255));
            CHECK(output[x] == (alpha << 24 | 0x563412));
        }
    }
}

int main() {
    checkCorners(384, 216, 10);
    checkCorners(96, 96, 48);
    checkCorners(160, 160, 80);
    checkCorners(5, 5, 2.5f);
    checkCorners(7, 3, 0);
    CHECK(seen(pixel(0, 0)) == 0 && seen(pixel(kSize - 1, kSize - 1)) == 0);  // round, like the icons beside it
    CHECK(seen(pixel(kSize / 2, 3)) == 255 && seen(pixel(3, kSize / 2)) == 255);
    const uint32_t back = pixel(kSize / 2, 8), frame = pixel(kSize / 2 - 25, kSize / 2 + 5), play = pixel(kSize / 2 - 2, kSize / 2 + 5);
    CHECK(red(back) > 200 && green(back) < 90);
    CHECK(red(frame) > 250 && green(frame) > 250);
    CHECK(red(play) > 180 && green(play) < 90);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) CHECK(std::abs(seen(pixel(x, y)) - seen(pixel(kSize - 1 - x, y))) <= 1);
}
