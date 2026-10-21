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

// ---------------------------------------------------------------------------
// Decoder
// ---------------------------------------------------------------------------

namespace {

const std::string kSession = "TEST      ";

DecodeStatus decode(const std::vector<uint8_t>& packet, PacketView& view) {
    return decodePacket(packet.data(), packet.size(), view);
}

// Walks the decoded blocks and copies each message out, for easy comparison.
std::vector<std::vector<uint8_t>> collectMessages(const PacketView& view) {
    std::vector<std::vector<uint8_t>> out;
    std::size_t offset = 0;
    MessageView msg;
    while (view.next(offset, msg)) {
        out.emplace_back(msg.data, msg.data + msg.length);
    }
    return out;
}

// A bare 20-byte header with the given count (for control and corrupt packets).
std::vector<uint8_t> headerOnly(uint16_t count, uint64_t sequence = 1) {
    std::vector<uint8_t> packet(HEADER_SIZE, 0);
    std::copy(kSession.begin(), kSession.end(), packet.begin());
    write_be64(packet.data() + SESSION_SIZE, sequence);
    write_be16(packet.data() + SESSION_SIZE + SEQUENCE_SIZE, count);
    return packet;
}

void setCount(std::vector<uint8_t>& packet, uint16_t count) {
    write_be16(packet.data() + SESSION_SIZE + SEQUENCE_SIZE, count);
}

}  // namespace

TEST(MoldUdpDecodeTest, RoundTripsOneMessage) {
    const std::vector<std::vector<uint8_t>> messages = {{0x41, 0x42, 0x43}};
    const auto packet = buildMoldPacket(kSession, 42, messages);

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(view.session, kSession);
    EXPECT_EQ(view.sequence, 42u);
    EXPECT_EQ(view.count, 1);
    EXPECT_EQ(view.kind, PacketKind::Data);
    EXPECT_EQ(collectMessages(view), messages);
}

TEST(MoldUdpDecodeTest, RoundTripsSeveralMessagesOfDifferentLengths) {
    const std::vector<std::vector<uint8_t>> messages = {
        std::vector<uint8_t>(12, 0x11),
        std::vector<uint8_t>(39, 0x22),
        std::vector<uint8_t>(1, 0x33),
        std::vector<uint8_t>(36, 0x44),
    };
    const auto packet = buildMoldPacket(kSession, 1000, messages);

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(view.sequence, 1000u);
    EXPECT_EQ(view.count, 4);
    EXPECT_EQ(collectMessages(view), messages);
}

TEST(MoldUdpDecodeTest, RoundTripsFullSizePacket) {
    // 20 header + 2 length + 1430 message = exactly 1452 bytes.
    const std::vector<std::vector<uint8_t>> messages = {std::vector<uint8_t>(1430, 0x5A)};
    const auto packet = buildMoldPacket(kSession, 7, messages);
    ASSERT_EQ(packet.size(), MAX_PACKET_SIZE);

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(collectMessages(view), messages);
}

TEST(MoldUdpDecodeTest, RoundTripsFirstTwoMessagesFromItchFile) {
    // First two messages of 12302019.NASDAQ_ITCH50 (without their length prefixes).
    const std::vector<uint8_t> systemEvent = {
        0x53, 0x00, 0x00, 0x00, 0x00, 0x0a, 0x11, 0xea, 0x0e, 0x8c, 0x43, 0x4f};
    const std::vector<uint8_t> stockDirectory = {
        0x52, 0x00, 0x01, 0x00, 0x00, 0x0a, 0x53, 0xa2, 0x88, 0x70, 0x58, 0x41, 0x20,
        0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x4e, 0x20, 0x00, 0x00, 0x00, 0x64, 0x4e,
        0x43, 0x5a, 0x20, 0x50, 0x4e, 0x20, 0x31, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x4e};
    ASSERT_EQ(systemEvent.size(), 12u);
    ASSERT_EQ(stockDirectory.size(), 39u);

    const auto packet = buildMoldPacket(kSession, 1, {systemEvent, stockDirectory});
    EXPECT_EQ(packet.size(), 75u);  // 20 + (2 + 12) + (2 + 39)

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(view.count, 2);

    const auto decoded = collectMessages(view);
    ASSERT_EQ(decoded.size(), 2u);
    EXPECT_EQ(decoded[0], systemEvent);
    EXPECT_EQ(decoded[1], stockDirectory);
    EXPECT_EQ(decoded[0][0], 'S');
    EXPECT_EQ(decoded[1][0], 'R');
}

TEST(MoldUdpDecodeTest, DecodesHeartbeat) {
    const auto packet = buildMoldPacket(kSession, 500, {});  // count 0 = heartbeat

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(view.kind, PacketKind::Heartbeat);
    EXPECT_EQ(view.sequence, 500u);
    EXPECT_EQ(view.count, HEARTBEAT_COUNT);

    std::size_t offset = 0;
    MessageView msg;
    EXPECT_FALSE(view.next(offset, msg));  // no messages to walk
}

TEST(MoldUdpDecodeTest, DecodesEndOfSession) {
    const auto packet = headerOnly(END_OF_SESSION_COUNT, 268744781);

    PacketView view;
    ASSERT_EQ(decode(packet, view), DecodeStatus::Ok);
    EXPECT_EQ(view.kind, PacketKind::EndOfSession);
    EXPECT_EQ(view.sequence, 268744781u);

    std::size_t offset = 0;
    MessageView msg;
    EXPECT_FALSE(view.next(offset, msg));
}

TEST(MoldUdpDecodeTest, RejectsHeartbeatWithExtraBytes) {
    auto packet = headerOnly(HEARTBEAT_COUNT);
    packet.push_back(0x00);

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::BadControlPacket);
}

TEST(MoldUdpDecodeTest, RejectsEndOfSessionWithExtraBytes) {
    auto packet = headerOnly(END_OF_SESSION_COUNT);
    packet.insert(packet.end(), {0x00, 0x01, 0xAA});

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::BadControlPacket);
}

TEST(MoldUdpDecodeTest, RejectsPacketShorterThanHeader) {
    const auto full = headerOnly(HEARTBEAT_COUNT);
    const std::vector<uint8_t> packet(full.begin(), full.begin() + 19);

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::TooShort);
    EXPECT_EQ(decodePacket(nullptr, 0, view), DecodeStatus::TooShort);
    EXPECT_EQ(decodePacket(packet.data(), 0, view), DecodeStatus::TooShort);
}

TEST(MoldUdpDecodeTest, RejectsBlockLengthPastEndOfPacket) {
    auto packet = buildMoldPacket(kSession, 1, {{0x01, 0x02, 0x03}});
    write_be16(packet.data() + HEADER_SIZE, 50);  // claims 50 bytes, only 3 present

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::BlockOverrun);
}

TEST(MoldUdpDecodeTest, RejectsTrailingBytesAfterLastBlock) {
    auto packet = buildMoldPacket(kSession, 1, {{0x01, 0x02, 0x03}});
    packet.push_back(0xEE);

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::TrailingBytes);
}

TEST(MoldUdpDecodeTest, RejectsCountLargerThanBlocks) {
    auto packet = buildMoldPacket(kSession, 1, {{0x01}, {0x02}});
    setCount(packet, 3);  // header says 3, only 2 blocks present

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::CountMismatch);
}

TEST(MoldUdpDecodeTest, RejectsCountSmallerThanBlocks) {
    auto packet = buildMoldPacket(kSession, 1, {{0x01}, {0x02}, {0x03}});
    setCount(packet, 2);  // third block becomes leftover bytes

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::TrailingBytes);
}

TEST(MoldUdpDecodeTest, RejectsDataCountWithNoBlocks) {
    const auto packet = headerOnly(1);  // says 1 message, has none

    PacketView view;
    EXPECT_EQ(decode(packet, view), DecodeStatus::CountMismatch);
}

TEST(MoldUdpDecodeTest, ResetsViewOnFailure) {
    auto good = buildMoldPacket(kSession, 99, {{0x01, 0x02}});
    PacketView view;
    ASSERT_EQ(decode(good, view), DecodeStatus::Ok);

    good.push_back(0xEE);  // now has trailing bytes
    ASSERT_NE(decode(good, view), DecodeStatus::Ok);
    EXPECT_EQ(view.sequence, 0u);
    EXPECT_EQ(view.blocks, nullptr);
    EXPECT_EQ(view.blocks_size, 0u);
}

TEST(MoldUdpTest, RejectsEndOfSessionCountAsDataPacket) {
    // 0xFFFF messages would be encoded as count 0xFFFF = end-of-session.
    const std::vector<std::vector<uint8_t>> messages(END_OF_SESSION_COUNT);
    EXPECT_THROW(buildMoldPacket(kSession, 1, messages), std::invalid_argument);
}
