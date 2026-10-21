#pragma once

#include <cstdint>

// Read a 2-byte big-endian unsigned integer.
inline uint16_t read_be16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

// Read a 6-byte big-endian unsigned integer (ITCH timestamps).
inline uint64_t read_be48(const uint8_t* p) {
    uint64_t value = 0;
    for (int i = 0; i < 6; i++) {
        value = (value << 8) | p[i];
    }
    return value;
}
