#include "../src/band.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

int main() {
    constexpr uint32_t kWidth = 2, kHeight = 720;
    std::vector<uint8_t> picture(kWidth * 4 * kHeight), out(kWidth * 4);
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t i = 0; i < kWidth * 4; ++i) picture[y * kWidth * 4 + i] = uint8_t(y * 255 / (kHeight - 1));
    const auto shade = [&](uint32_t y) {
        band::row(picture.data(), kWidth, kHeight, y, out.data());
        for (uint8_t value : out) CHECK(value == out[0]);
        return int(out[0]);
    };

    CHECK(band::topOf(kHeight) == 315);
    CHECK(shade(0) == 0 && shade(314) == 0);
    CHECK(shade(315) <= 1);
    CHECK(shade(719) >= 254);
    CHECK(std::abs(shade(517) - 127) <= 1);  // the middle of the picture in the middle of the band
    for (uint32_t y = 316; y < kHeight; ++y) CHECK(shade(y) >= shade(y - 1));
    const Glow glow(3);
    constexpr uint32_t kStride = kWidth + 2;
    std::vector<uint64_t> lit(kStride * kHeight, 77);
    for (size_t i = 0; i < picture.size(); ++i) picture[i] = uint8_t(i * 37 + i / 11);
    band::light<kWidth>(glow, picture.data(), kHeight, reinterpret_cast<uint8_t*>(lit.data()), kStride * sizeof(uint64_t));
    for (uint32_t y = 0; y < kHeight; ++y) {
        band::row(picture.data(), kWidth, kHeight, y, out.data());
        for (uint32_t x = 0; x < kWidth; ++x)
            CHECK(lit[y * kStride + x] == glow.pixel(out[x * 4], out[x * 4 + 1], out[x * 4 + 2]));
        for (uint32_t x = kWidth; x < kStride; ++x) CHECK(lit[y * kStride + x] == 77);
    }
    CHECK(lit[0] == 0x3C00000000000000);
    std::puts("band: ok");
}
