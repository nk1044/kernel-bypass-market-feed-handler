#include <gtest/gtest.h>
#include <cstdint>
#include "common/byte_order.h"

// 16-bit tests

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

TEST(ByteOrderTest, Reads16BitValueWithHighBitSet) {
    uint8_t bytes[] = {0x80, 0x00};
    EXPECT_EQ(read_be16(bytes), 32768);
}

// 32-bit tests

TEST(ByteOrderTest, ReadsKnown32BitValue) {
    uint8_t bytes[] = {0x01, 0x02, 0x03, 0x04};
    EXPECT_EQ(read_be32(bytes), 0x01020304U);
}

TEST(ByteOrderTest, Reads32BitValueAtOddAddress) {
    uint8_t bytes[] = {0xFF, 0x01, 0x02, 0x03, 0x04, 0xFF};
    EXPECT_EQ(read_be32(bytes + 1), 0x01020304U);
}

TEST(ByteOrderTest, ReadsMaximum32BitValue) {
    uint8_t bytes[] = {0xFF, 0xFF, 0xFF, 0xFF};
    EXPECT_EQ(read_be32(bytes), 0xFFFFFFFFU);
}

TEST(ByteOrderTest, Reads32BitValueWithHighBitSet) {
    uint8_t bytes[] = {0x80, 0x00, 0x00, 0x00};
    EXPECT_EQ(read_be32(bytes), 0x80000000U);
}

// 48-bit tests

TEST(ByteOrderTest, ReadsKnown48BitValue) {
    uint8_t bytes[] = {0x0a, 0x11, 0xea, 0x0e, 0x8c, 0x43};
    EXPECT_EQ(read_be48(bytes), 11072057543747ULL);
}

TEST(ByteOrderTest, Reads48BitValueAtOddAddress) {
    uint8_t bytes[] = {
        0xFF, 0x0a, 0x11, 0xea, 0x0e, 0x8c, 0x43, 0xFF
    };
    EXPECT_EQ(read_be48(bytes + 1), 11072057543747ULL);
}

TEST(ByteOrderTest, ReadsMaximum48BitValue) {
    uint8_t bytes[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    EXPECT_EQ(read_be48(bytes), 0xFFFFFFFFFFFFULL);
}

TEST(ByteOrderTest, Reads48BitValueWithHighBitSet) {
    uint8_t bytes[] = {0x80, 0x00, 0x00, 0x00, 0x00, 0x00};
    EXPECT_EQ(read_be48(bytes), 0x800000000000ULL);
}

// 64-bit tests

TEST(ByteOrderTest, ReadsKnown64BitValue) {
    uint8_t bytes[] = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08
    };
    EXPECT_EQ(read_be64(bytes), 0x0102030405060708ULL);
}

TEST(ByteOrderTest, Reads64BitValueAtOddAddress) {
    uint8_t bytes[] = {
        0xFF, 0x01, 0x02, 0x03, 0x04,
        0x05, 0x06, 0x07, 0x08, 0xFF
    };
    EXPECT_EQ(read_be64(bytes + 1), 0x0102030405060708ULL);
}

TEST(ByteOrderTest, ReadsMaximum64BitValue) {
    uint8_t bytes[] = {
        0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF
    };
    EXPECT_EQ(read_be64(bytes), 0xFFFFFFFFFFFFFFFFULL);
}

TEST(ByteOrderTest, Reads64BitValueWithHighBitSet) {
    uint8_t bytes[] = {
        0x80, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00
    };
    EXPECT_EQ(read_be64(bytes), 0x8000000000000000ULL);
}

// ITCH file tests

TEST(ByteOrderTest, ReadsFirstMessageLengthFromFile) {
    uint8_t bytes[] = {0x00, 0x0c};
    EXPECT_EQ(read_be16(bytes), 12);
}
