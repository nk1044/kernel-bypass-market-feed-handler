#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "moldudp/moldudp64.h"
#include "common/byte_order.h"

using namespace moldudp;

TEST(MoldUdpTest, BuildsPacketHeaderCorrectly) {
    std::string session = "0123456789";
    uint64_t sequence = 0x0102030405060708ULL;

    std::vector<std::vector<uint8_t>> messages = {
        {0xAA, 0xBB, 0xCC}
    };

    auto packet = buildMoldPacket(session, sequence, messages);

    ASSERT_GE(packet.size(), HEADER_SIZE);

    // Session
    for (std::size_t i = 0; i < SESSION_SIZE; ++i) {
        EXPECT_EQ(packet[i], static_cast<uint8_t>(session[i]));
    }

    // Sequence number
    EXPECT_EQ(read_be64(packet.data() + 10), sequence);

    // Message count
    EXPECT_EQ(read_be16(packet.data() + 18), 1);
}

TEST(MoldUdpTest, EncodesMessageLengthAndBytes) {
    std::string session = "0123456789";

    std::vector<std::vector<uint8_t>> messages = {
        {0xAA, 0xBB, 0xCC},
        {0x11, 0x22}
    };

    auto packet = buildMoldPacket(session, 1, messages);

    // First message starts after the 20-byte header.
    EXPECT_EQ(read_be16(packet.data() + 20), 3);
    EXPECT_EQ(packet[22], 0xAA);
    EXPECT_EQ(packet[23], 0xBB);
    EXPECT_EQ(packet[24], 0xCC);

    // Second message follows the first length prefix and payload.
    EXPECT_EQ(read_be16(packet.data() + 25), 2);
    EXPECT_EQ(packet[27], 0x11);
    EXPECT_EQ(packet[28], 0x22);

    EXPECT_EQ(packet.size(), 29);
}

TEST(MoldUdpTest, BuildsPacketWithNoMessages) {
    auto packet = buildMoldPacket("0123456789", 100, {});

    ASSERT_EQ(packet.size(), HEADER_SIZE);
    EXPECT_EQ(read_be64(packet.data() + 10), 100);
    EXPECT_EQ(read_be16(packet.data() + 18), 0);
}

TEST(MoldUdpTest, RejectsInvalidSessionLength) {
    EXPECT_THROW(
        buildMoldPacket("short", 1, {}),
        std::invalid_argument
    );

    EXPECT_THROW(
        buildMoldPacket("session-too-long", 1, {}),
        std::invalid_argument
    );
}

TEST(MoldUdpTest, RejectsPacketExceedingMaximumSize) {
    // Header is 20 bytes; this message would make the packet 1453 bytes.
    std::vector<uint8_t> largeMessage(1431, 0xAA);

    EXPECT_THROW(
        buildMoldPacket("0123456789", 1, {largeMessage}),
        std::invalid_argument
    );
}

TEST(MoldUdpTest, RejectsTooManyMessages) {
    std::vector<std::vector<uint8_t>> messages(65536);

    EXPECT_THROW(
        buildMoldPacket("0123456789", 1, messages),
        std::invalid_argument
    );
}
