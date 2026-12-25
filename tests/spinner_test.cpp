#include "../src/spinner.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace spinner;

static std::vector<uint8_t> drawn(uint64_t ms) {
    std::vector<uint8_t> pixels(size_t(kSize) * kSize);
    const Arc arc = arcAt(ms);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) pixels[size_t(y) * kSize + x] = shade(arc, x, y);
    return pixels;
}

static float apart(float a, float b) {
    const float turns = std::abs(a - b);
    return std::min(turns, 1 - turns);
}

int main(int count, char** words) {
    // For a look at it: writes grey frames of the first seconds to stdout.
    if (count > 1 && !std::strcmp(words[1], "--frames")) {
        for (uint64_t ms = 0; ms < 5600; ms += 33) {
            const auto pixels = drawn(ms);
            std::fwrite(pixels.data(), 1, pixels.size(), stdout);
        }
        return 0;
    }
    float shortest = 1, longest = 0;
    for (uint64_t ms = 0; ms < 60000; ++ms) {
        const Arc now = arcAt(ms), next = arcAt(ms + 1);
        CHECK(now.start >= 0 && now.start < 1);
        CHECK(apart(now.start, next.start) < 0.01f && std::abs(now.length - next.length) < 0.01f);  // it never jumps
        shortest = std::min(shortest, now.length);
        longest = std::max(longest, now.length);
    }
    CHECK(shortest < 0.05f && longest > 0.7f && longest < 1);

    for (uint64_t ms = 0; ms < 2800; ms += 100) {
        const auto pixels = drawn(ms);
        size_t lit = 0;
        for (int i = 0; i < kSize; ++i)
            CHECK(!pixels[i] && !pixels[size_t(kSize - 1) * kSize + i] && !pixels[size_t(i) * kSize] && !pixels[size_t(i) * kSize + kSize - 1]);
        CHECK(!pixels[size_t(kSize / 2) * kSize + kSize / 2]);
        for (uint8_t pixel : pixels) lit += pixel > 200;
        const double ring = 2 * std::numbers::pi * kRadius * kStroke, expected = ring * arcAt(ms).length;
        CHECK(lit > expected * 0.8 && lit < expected * 1.1 + kStroke * kStroke);
    }
    std::puts("spinner: ok");
}
