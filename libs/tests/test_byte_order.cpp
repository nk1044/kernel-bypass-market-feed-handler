#include <gtest/gtest.h>
#include <cstdint>
#include "common/byte_order.h"

TEST(ByteOrderTest, ReadsKnown16BitValue) {
    uint8_t bytes[] = {0x01, 0x02};
    EXPECT_EQ(read_be16(bytes), 0x0102);
}

TEST(ByteOrderTest, Reads16BitValueAtOddAddress) {
    uint8_t bytes[] = {0xFF, 0x01, 0x02, 0xFF};
    EXPECT_EQ(read_be16(bytes + 1), 0x0102);
}

TEST(ByteOrderTest, ReadsMaximum16BitValue) {
    uint8_t bytes[] = {0xFF, 0xFF};
    EXPECT_EQ(read_be16(bytes), 65535);
}

TEST(ByteOrderTest, ReadsKnown48BitValue) {
    uint8_t bytes[] = {0x0a, 0x11, 0xea, 0x0e, 0x8c, 0x43};
    EXPECT_EQ(read_be48(bytes), 11072057543747ULL);
}

TEST(ByteOrderTest, Reads48BitValueAtOddAddress) {
    uint8_t bytes[] = {0xFF, 0x0a, 0x11, 0xea, 0x0e, 0x8c, 0x43, 0xFF};
    EXPECT_EQ(read_be48(bytes + 1), 11072057543747ULL);
}

TEST(ByteOrderTest, ReadsMaximum48BitValue) {
    uint8_t bytes[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    EXPECT_EQ(read_be48(bytes), 0xFFFFFFFFFFFFULL);
}
