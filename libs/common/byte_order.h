#pragma once

#include <cstdint>
#include <cstddef>


/*

*(uint16_t*)p has three problems:
    1. Unaligned access: p may not be aligned to a 2-byte boundary. Some CPUs crash; others incur a performance penalty.
    2. Strict aliasing: Accessing memory through an incompatible pointer type can cause undefined behavior.
    3. Endianness: It interprets bytes using the CPU's native byte order, not necessarily big-endian.

*/

template <std::size_t N>
inline uint64_t read_be(const uint8_t* p) {
    static_assert(N >= 1 && N <= 8, "N must be between 1 and 8");

    uint64_t value = 0;

    for (std::size_t i = 0; i < N; ++i) {
        value = (value << 8) | p[i];
    }

    return value;
}

inline uint16_t read_be16(const uint8_t* p) {
    return static_cast<uint16_t>(read_be<2>(p));
}

inline uint32_t read_be32(const uint8_t* p) {
    return static_cast<uint32_t>(read_be<4>(p));
}

inline uint64_t read_be48(const uint8_t* p) {
    return read_be<6>(p);
}

inline uint64_t read_be64(const uint8_t* p) {
    return read_be<8>(p);
}

// Write a 2-byte big-endian unsigned integer.
inline void write_be16(uint8_t* p, uint16_t value) {
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
}

// Write an 8-byte big-endian unsigned integer.
inline void write_be64(uint8_t* p, uint64_t value) {
    for (int i = 7; i >= 0; --i) {
        p[i] = static_cast<uint8_t>(value);
        value >>= 8;
    }
}