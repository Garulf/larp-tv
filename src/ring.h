// The ring buffers the game's movie sound goes through. The game's own lock is the caller's business.
// No Windows or game code here: tests/ring_test.cpp runs it on the build machine.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace ring {

struct Reader {
    uint32_t reads, writes;  // where, in bytes
    uint32_t waiting;        // bytes written and not read yet
    uint32_t base;
};

// Leaves only the oldest MOST bytes waiting.
inline void shorten(Reader& reader, uint32_t size, uint32_t most) {
    if (reader.waiting <= most) return;
    reader.waiting = most;
    reader.writes = (reader.reads + most) % size + reader.base;
}

// Replaces all the bytes that wait with the ones at FROM.
inline void replace(uint8_t* data, const Reader& reader, uint32_t size, const uint8_t* from) {
    if (reader.reads >= size || reader.waiting > size) return;
    const uint32_t untilEnd = std::min(reader.waiting, size - reader.reads);
    memcpy(data + reader.reads, from, untilEnd);
    memcpy(data, from + untilEnd, reader.waiting - untilEnd);
}

}  // namespace ring
