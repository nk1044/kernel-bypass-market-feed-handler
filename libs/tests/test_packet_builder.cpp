#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "common/byte_order.h"
#include "moldudp/moldudp64.h"
#include "moldudp/packet_builder.h"

using namespace moldudp;

namespace {

const Session kSession = makeSession("TEST");

// Decodes the builder's packet and copies the messages out.
std::vector<std::vector<uint8_t>> decodeMessages(const PacketBuilder& builder, PacketView& view) {
    EXPECT_EQ(decodePacket(builder.data(), builder.size(), view), DecodeStatus::Ok);

    std::vector<std::vector<uint8_t>> out;
    std::size_t offset = 0;
    MessageView msg;
    while (view.next(offset, msg)) {
        out.emplace_back(msg.data, msg.data + msg.length);
    }
    return out;
}

}  // namespace

TEST(SessionTest, PadsWithSpaces) {
    Session s = makeSession("ABC");
    EXPECT_EQ(std::string(s.data(), s.size()), "ABC       ");
}

TEST(SessionTest, CutsLongNames) {
    Session s = makeSession("0123456789XYZ");
    EXPECT_EQ(std::string(s.data(), s.size()), "0123456789");
}

TEST(PacketBuilderTest, EmptyPacketIsHeaderOnly) {
    PacketBuilder builder;
    builder.reset(kSession, 7);
    builder.finish();

    EXPECT_EQ(builder.size(), HEADER_SIZE);
    EXPECT_EQ(builder.messageCount(), 0);
    EXPECT_EQ(read_be64(builder.data() + SESSION_SIZE), 7u);
}

TEST(PacketBuilderTest, RoundTripsThroughDecoder) {
    PacketBuilder builder;
    builder.reset(kSession, 1000);

    std::vector<std::vector<uint8_t>> messages = {
        std::vector<uint8_t>(36, 'A'),
        std::vector<uint8_t>(19, 'D'),
        std::vector<uint8_t>(35, 'U'),
    };
    for (const auto& m : messages) {
        ASSERT_TRUE(builder.tryAppend(m.data(), static_cast<uint16_t>(m.size())));
    }
    builder.finish();

    PacketView view;
    auto decoded = decodeMessages(builder, view);

    EXPECT_EQ(view.session, std::string_view(kSession.data(), SESSION_SIZE));
    EXPECT_EQ(view.sequence, 1000u);
    EXPECT_EQ(view.count, 3);
    EXPECT_EQ(decoded, messages);
    EXPECT_EQ(builder.nextSequence(), 1003u);
}

TEST(PacketBuilderTest, MatchesVectorBuilder) {
    std::vector<std::vector<uint8_t>> messages = {{1, 2, 3}, {4, 5}};

    PacketBuilder builder;
    builder.reset(kSession, 42);
    for (const auto& m : messages) {
        builder.tryAppend(m.data(), static_cast<uint16_t>(m.size()));
    }
    builder.finish();

    auto expected = buildMoldPacket(std::string(kSession.data(), SESSION_SIZE), 42, messages);
    std::vector<uint8_t> got(builder.data(), builder.data() + builder.size());
    EXPECT_EQ(got, expected);
}

TEST(PacketBuilderTest, AcceptsExactlyFullPacket) {
    PacketBuilder builder;
    builder.reset(kSession, 1);

    // 20 header + 2 length + 1430 = 1452 exactly.
    std::vector<uint8_t> big(1430, 0x5A);
    EXPECT_TRUE(builder.tryAppend(big.data(), 1430));
    EXPECT_EQ(builder.size(), MAX_PACKET_SIZE);

    uint8_t one = 1;
    EXPECT_FALSE(builder.tryAppend(&one, 1));
}

TEST(PacketBuilderTest, RefusesOneByteOverAndLeavesPacketUnchanged) {
    PacketBuilder builder;
    builder.reset(kSession, 1);

    std::vector<uint8_t> big(1431, 0x5A);
    EXPECT_FALSE(builder.tryAppend(big.data(), 1431));
    EXPECT_EQ(builder.size(), HEADER_SIZE);
    EXPECT_EQ(builder.messageCount(), 0);
}

TEST(PacketBuilderTest, RespectsMaxMessages) {
    PacketBuilder builder(2);
    builder.reset(kSession, 1);

    uint8_t msg[5] = {};
    EXPECT_TRUE(builder.tryAppend(msg, 5));
    EXPECT_TRUE(builder.tryAppend(msg, 5));
    EXPECT_FALSE(builder.tryAppend(msg, 5));
    EXPECT_EQ(builder.messageCount(), 2);
}

TEST(PacketBuilderTest, ResetStartsFresh) {
    PacketBuilder builder;
    builder.reset(kSession, 1);
    uint8_t msg[5] = {};
    builder.tryAppend(msg, 5);

    builder.reset(kSession, 50);
    builder.finish();

    EXPECT_EQ(builder.size(), HEADER_SIZE);
    EXPECT_EQ(builder.firstSequence(), 50u);
}

TEST(ControlPacketTest, HeartbeatDecodes) {
    uint8_t buffer[HEADER_SIZE];
    ASSERT_EQ(buildHeartbeat(buffer, kSession, 555), HEADER_SIZE);

    PacketView view;
    ASSERT_EQ(decodePacket(buffer, HEADER_SIZE, view), DecodeStatus::Ok);
    EXPECT_EQ(view.kind, PacketKind::Heartbeat);
    EXPECT_EQ(view.sequence, 555u);
}

TEST(ControlPacketTest, EndOfSessionDecodes) {
    uint8_t buffer[HEADER_SIZE];
    ASSERT_EQ(buildEndOfSession(buffer, kSession, 999), HEADER_SIZE);

    PacketView view;
    ASSERT_EQ(decodePacket(buffer, HEADER_SIZE, view), DecodeStatus::Ok);
    EXPECT_EQ(view.kind, PacketKind::EndOfSession);
    EXPECT_EQ(view.sequence, 999u);
}
