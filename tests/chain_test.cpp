#include "../src/chain.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

static constexpr uintptr_t kGame = 0x6FFFEFC80000, kRelay = kGame + 0x10000000, kGate = kRelay + 0x40, kSlot = kRelay + 0x800, kPlugin = 0x6FFFD6000000;
static constexpr uint8_t kStarts[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCF};

static std::map<uintptr_t, uint8_t> memory;

static void put(uintptr_t at, const std::vector<uint8_t>& bytes) {
    for (size_t i = 0; i < bytes.size(); ++i) memory[at + i] = bytes[i];
}
static void putAddress(uintptr_t at, uintptr_t address) {
    for (int i = 0; i < 8; ++i) memory[at + i] = uint8_t(address >> (8 * i));
}
static void putNear(uintptr_t at, std::vector<uint8_t> code, uintptr_t to) {
    const uint32_t distance = uint32_t(to - (at + code.size() + 4));
    for (int i = 0; i < 4; ++i) code.push_back(uint8_t(distance >> (8 * i)));
    put(at, code);
}
static bool read(uintptr_t at, void* out, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        const auto found = memory.find(at + i);
        if (found == memory.end()) return false;
        static_cast<uint8_t*>(out)[i] = found->second;
    }
    return true;
}
static bool isPlugin(uintptr_t at) { return at >= kPlugin && at < kPlugin + 0x1000000; }

static void unhooked() {
    memory.clear();
    put(kGame, {std::begin(kStarts), std::end(kStarts)});
}
static void hooked() {
    unhooked();
    putNear(kGame, {0xE9}, kRelay);
    put(kRelay, {0xFF, 0x25, 0, 0, 0, 0});
    putAddress(kRelay + 6, kPlugin + 0x1230);
    put(kPlugin + 0x1230, {0x55, 0x48, 0x89, 0xE5, 0x90, 0x90, 0x90, 0x90});
}

static void aFunctionAsItWasHasNoHooker() {
    unhooked();
    CHECK(!chain::isHooked(kGame, kStarts, read));
    CHECK(chain::jumpFrom(kGame, read) == 0);
    CHECK(chain::hookerOf(kGame, read, isPlugin) == 0);
}

static void findsTheOtherPlugin() {
    hooked();
    CHECK(chain::isHooked(kGame, kStarts, read));
    CHECK(chain::jumpFrom(kGame, read) == kRelay);
    CHECK(chain::jumpFrom(kRelay, read) == kPlugin + 0x1230);
    CHECK(chain::hookerOf(kGame, read, isPlugin) == kPlugin + 0x1230);
}

static void goesThroughAGateWithItsAddressElsewhere() {
    hooked();
    putAddress(kRelay + 6, kGate);
    putNear(kGate, {0xFF, 0x25}, kSlot);
    putAddress(kSlot, kPlugin + 0x1230);
    CHECK(chain::hookerOf(kGame, read, isPlugin) == kPlugin + 0x1230);
}

static void followsAJumpBackwards() {
    hooked();
    putNear(kGame, {0xE9}, kGame - 0x500000);
    put(kGame - 0x500000, {0xFF, 0x25, 0, 0, 0, 0});
    putAddress(kGame - 0x500000 + 6, kPlugin + 0x40);
    CHECK(chain::hookerOf(kGame, read, isPlugin) == kPlugin + 0x40);
}

static void anotherBuildOfTheGameIsNotAHook() {
    hooked();
    memory[kGame + 7] ^= 1;
    CHECK(!chain::isHooked(kGame, kStarts, read));
}

static void givesUpOnAWayThatLeadsNowhere() {
    hooked();
    putAddress(kRelay + 6, 0x1234);
    CHECK(chain::hookerOf(kGame, read, isPlugin) == 0);
    putAddress(kRelay + 6, kGame);  // round and round
    CHECK(chain::hookerOf(kGame, read, isPlugin) == 0);
    memory.clear();
    CHECK(!chain::isHooked(kGame, kStarts, read) && chain::hookerOf(kGame, read, isPlugin) == 0);
}

int main() {
    aFunctionAsItWasHasNoHooker();
    findsTheOtherPlugin();
    goesThroughAGateWithItsAddressElsewhere();
    followsAJumpBackwards();
    anotherBuildOfTheGameIsNotAHook();
    givesUpOnAWayThatLeadsNowhere();
    std::puts("chain: ok");
}
