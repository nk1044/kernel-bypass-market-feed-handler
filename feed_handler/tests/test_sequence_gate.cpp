// Sequence gate state machine tests. No network: packets are built in memory
// and fed straight to the gate.

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/byte_order.h"
#include "moldudp/moldudp64.h"
#include "moldudp/packet_builder.h"
#include "recovery/sequence_gate.h"

using namespace recovery;
using namespace moldudp;

namespace {

const std::string kSession = "TEST      ";
constexpr uint64_t MS = 1'000'000;

// Records everything the gate does.
struct RecordingSink {
    std::vector<uint64_t> delivered;  // sequence numbers, in delivery order
    std::vector<std::pair<uint64_t, uint16_t>> requests;
    std::vector<std::pair<uint64_t, uint64_t>> stale;

    void deliver(uint64_t sequence, const uint8_t* message, uint16_t length) {
        // Each test message carries its own sequence number, so we can check
        // the gate passed the right bytes for the right sequence.
        EXPECT_EQ(length, 8);
        EXPECT_EQ(read_be64(message), sequence);
        delivered.push_back(sequence);
    }
    void requestRetransmission(uint64_t first, uint16_t count) {
        requests.emplace_back(first, count);
    }
    void onStale(uint64_t first, uint64_t count) {
        stale.emplace_back(first, count);
    }
};

// A packet with messages [first, first + count); message i holds its sequence.
std::vector<uint8_t> dataPacket(uint64_t first, uint16_t count) {
    std::vector<std::vector<uint8_t>> messages;
    for (uint64_t seq = first; seq < first + count; ++seq) {
        std::vector<uint8_t> msg(8);
        write_be64(msg.data(), seq);
        messages.push_back(msg);
    }
    return buildMoldPacket(kSession, first, messages);
}

std::vector<uint8_t> heartbeat(uint64_t next) {
    std::vector<uint8_t> packet(HEADER_SIZE);
    buildHeartbeat(packet.data(), makeSession("TEST"), next);
    return packet;
}

std::vector<uint8_t> endOfSession(uint64_t next) {
    std::vector<uint8_t> packet(HEADER_SIZE);
    buildEndOfSession(packet.data(), makeSession("TEST"), next);
    return packet;
}

class SequenceGateTest : public ::testing::Test {
protected:
    RecordingSink sink;
    GateConfig config;
    std::unique_ptr<SequenceGate<RecordingSink>> gate;
    uint64_t now = 0;

    void SetUp() override {
        config.buffer_slots = 8;
        config.request_timeout_ns = 10 * MS;
        config.max_retries = 2;
        config.max_request = 100;
        gate = std::make_unique<SequenceGate<RecordingSink>>(sink, config);
    }

    void feed(const std::vector<uint8_t>& packet) {
        PacketView view;
        ASSERT_EQ(decodePacket(packet.data(), packet.size(), view), DecodeStatus::Ok);
        gate->onPacket(packet.data(), packet.size(), view, now);
    }

    std::vector<uint64_t> range(uint64_t first, uint64_t last) {
        std::vector<uint64_t> out;
        for (uint64_t s = first; s <= last; ++s) {
            out.push_back(s);
        }
        return out;
    }
};

}  // namespace

TEST_F(SequenceGateTest, InOrderPacketsAreDelivered) {
    feed(dataPacket(1, 3));
    feed(dataPacket(4, 2));

    EXPECT_EQ(sink.delivered, range(1, 5));
    EXPECT_EQ(gate->expected(), 6u);
    EXPECT_EQ(gate->state(), GateState::InSync);
    EXPECT_TRUE(sink.requests.empty());
}

TEST_F(SequenceGateTest, DuplicatePacketIsDropped) {
    feed(dataPacket(1, 3));
    feed(dataPacket(1, 3));

    EXPECT_EQ(sink.delivered, range(1, 3));
    EXPECT_EQ(gate->stats().duplicates, 1u);
}

TEST_F(SequenceGateTest, OverlapDeliversOnlyNewMessages) {
    feed(dataPacket(1, 3));
    feed(dataPacket(2, 4));  // 2,3 old; 4,5 new

    EXPECT_EQ(sink.delivered, range(1, 5));
    EXPECT_EQ(gate->stats().overlaps, 1u);
}

TEST_F(SequenceGateTest, GapIsBufferedRequestedAndFilled) {
    feed(dataPacket(1, 2));
    feed(dataPacket(6, 2));  // 3,4,5 missing

    EXPECT_EQ(gate->state(), GateState::Recovering);
    ASSERT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(sink.requests[0], (std::pair<uint64_t, uint16_t>{3, 3}));
    EXPECT_EQ(sink.delivered, range(1, 2));  // 6,7 wait in the buffer

    feed(dataPacket(3, 3));  // the retransmission

    EXPECT_EQ(sink.delivered, range(1, 7));
    EXPECT_EQ(gate->state(), GateState::InSync);
    EXPECT_EQ(gate->bufferedPackets(), 0u);
}

TEST_F(SequenceGateTest, FirstPacketMissing) {
    feed(dataPacket(5, 2));

    ASSERT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(sink.requests[0], (std::pair<uint64_t, uint16_t>{1, 4}));

    feed(dataPacket(1, 4));
    EXPECT_EQ(sink.delivered, range(1, 6));
}

TEST_F(SequenceGateTest, ReorderedPacketNeedsNoSecondRequest) {
    feed(dataPacket(1, 2));
    feed(dataPacket(5, 2));  // 3,4 late
    feed(dataPacket(7, 2));
    feed(dataPacket(3, 2));  // the late packet arrives on its own

    EXPECT_EQ(sink.delivered, range(1, 8));
    EXPECT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, GapInsideAGap) {
    feed(dataPacket(1, 1));
    feed(dataPacket(5, 1));   // missing 2-4
    feed(dataPacket(10, 1));  // missing 6-9 as well

    feed(dataPacket(2, 3));   // first hole filled -> 1..5 delivered
    EXPECT_EQ(sink.delivered, range(1, 5));

    // The gate now asks for the second hole.
    ASSERT_EQ(sink.requests.back(), (std::pair<uint64_t, uint16_t>{6, 4}));

    feed(dataPacket(6, 4));
    EXPECT_EQ(sink.delivered, range(1, 10));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, DuplicateRetransmissionIsHarmless) {
    feed(dataPacket(1, 1));
    feed(dataPacket(4, 1));
    feed(dataPacket(2, 2));
    feed(dataPacket(2, 2));  // the server answered twice

    EXPECT_EQ(sink.delivered, range(1, 4));
    EXPECT_EQ(gate->stats().duplicates, 1u);
}

TEST_F(SequenceGateTest, LostRetransmissionIsRequestedAgain) {
    feed(dataPacket(1, 1));
    feed(dataPacket(5, 1));
    ASSERT_EQ(sink.requests.size(), 1u);

    now += 5 * MS;
    gate->onTimer(now);  // not yet
    EXPECT_EQ(sink.requests.size(), 1u);

    now += 6 * MS;
    gate->onTimer(now);  // timed out -> resend
    ASSERT_EQ(sink.requests.size(), 2u);
    EXPECT_EQ(sink.requests[1], (std::pair<uint64_t, uint16_t>{2, 3}));
    EXPECT_EQ(gate->stats().timeouts, 1u);

    feed(dataPacket(2, 3));
    EXPECT_EQ(sink.delivered, range(1, 5));
}

TEST_F(SequenceGateTest, GivesUpAfterMaxRetriesAndMarksStale) {
    feed(dataPacket(1, 1));
    feed(dataPacket(5, 2));

    for (int i = 0; i < 3; ++i) {
        now += 11 * MS;
        gate->onTimer(now);
    }

    ASSERT_EQ(sink.stale.size(), 1u);
    EXPECT_EQ(sink.stale[0], (std::pair<uint64_t, uint64_t>{2, 3}));
    EXPECT_EQ(gate->stats().messages_lost, 3u);

    // It skipped the hole and delivered what it had.
    EXPECT_EQ(sink.delivered, (std::vector<uint64_t>{1, 5, 6}));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, HeartbeatRevealsLostTail) {
    feed(dataPacket(1, 3));
    feed(heartbeat(6));  // 4 and 5 were sent but never arrived

    EXPECT_EQ(gate->state(), GateState::Recovering);
    ASSERT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(sink.requests[0], (std::pair<uint64_t, uint16_t>{4, 2}));

    feed(dataPacket(4, 2));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, HeartbeatWithoutGapChangesNothing) {
    feed(dataPacket(1, 3));
    feed(heartbeat(4));

    EXPECT_EQ(gate->state(), GateState::InSync);
    EXPECT_TRUE(sink.requests.empty());
    EXPECT_EQ(gate->stats().heartbeats, 1u);
}

TEST_F(SequenceGateTest, EndOfSessionFinishesOnlyWhenComplete) {
    feed(dataPacket(1, 3));
    feed(endOfSession(6));  // 4,5 missing

    EXPECT_TRUE(gate->ended());
    EXPECT_FALSE(gate->finished());

    feed(dataPacket(4, 2));
    EXPECT_TRUE(gate->finished());
}

TEST_F(SequenceGateTest, LargeGapIsRequestedInChunks) {
    feed(dataPacket(1, 1));
    feed(dataPacket(252, 1));  // 250 missing, max_request = 100

    EXPECT_EQ(sink.requests.back(), (std::pair<uint64_t, uint16_t>{2, 100}));

    feed(dataPacket(2, 100));
    EXPECT_EQ(sink.requests.back(), (std::pair<uint64_t, uint16_t>{102, 100}));

    feed(dataPacket(102, 100));
    EXPECT_EQ(sink.requests.back(), (std::pair<uint64_t, uint16_t>{202, 50}));

    feed(dataPacket(202, 50));
    EXPECT_EQ(sink.delivered, range(1, 252));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, FullBufferGivesUp) {
    feed(dataPacket(1, 1));

    // 8 buffer slots; message 2 never comes.
    for (uint64_t seq = 3; seq <= 10; ++seq) {
        feed(dataPacket(seq, 1));
    }
    EXPECT_EQ(gate->bufferedPackets(), 8u);
    EXPECT_TRUE(sink.stale.empty());

    feed(dataPacket(11, 1));  // no room -> skip message 2

    ASSERT_EQ(sink.stale.size(), 1u);
    EXPECT_EQ(sink.stale[0], (std::pair<uint64_t, uint64_t>{2, 1}));

    std::vector<uint64_t> want = {1};
    for (uint64_t s = 3; s <= 11; ++s) {
        want.push_back(s);
    }
    EXPECT_EQ(sink.delivered, want);
}

TEST_F(SequenceGateTest, EveryMessageExactlyOnceUnderShuffledInput) {
    // 200 packets of 3 messages, with duplicates and a reversed block.
    std::vector<std::vector<uint8_t>> packets;
    for (uint64_t i = 0; i < 200; ++i) {
        packets.push_back(dataPacket(1 + i * 3, 3));
    }
    std::vector<std::vector<uint8_t>> input;
    for (std::size_t i = 0; i < packets.size(); ++i) {
        input.push_back(packets[i]);
        if (i % 10 == 0) {
            input.push_back(packets[i]);  // duplicate
        }
    }
    std::swap(input[50], input[53]);
    std::swap(input[120], input[121]);

    config.buffer_slots = 64;
    gate = std::make_unique<SequenceGate<RecordingSink>>(sink, config);

    for (const auto& p : input) {
        feed(p);
    }

    EXPECT_EQ(sink.delivered, range(1, 600));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, ReplyArrivingInPiecesDoesNotTriggerNewRequests) {
    feed(dataPacket(1, 1));
    feed(dataPacket(62, 1));  // 2..61 missing: one request for 60 messages
    ASSERT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(sink.requests[0], (std::pair<uint64_t, uint16_t>{2, 60}));

    // The server answers in three packets; none of them may cause a new request.
    feed(dataPacket(2, 20));
    feed(dataPacket(22, 20));
    EXPECT_EQ(sink.requests.size(), 1u);

    feed(dataPacket(42, 20));
    EXPECT_EQ(sink.requests.size(), 1u);
    EXPECT_EQ(sink.delivered, range(1, 62));
    EXPECT_EQ(gate->state(), GateState::InSync);
}

TEST_F(SequenceGateTest, TimeoutAfterPartialReplyAsksOnlyForTheRest) {
    feed(dataPacket(1, 1));
    feed(dataPacket(62, 1));
    feed(dataPacket(2, 20));  // only the first reply packet arrives

    now += 11 * MS;
    gate->onTimer(now);

    ASSERT_EQ(sink.requests.size(), 2u);
    EXPECT_EQ(sink.requests[1], (std::pair<uint64_t, uint16_t>{22, 40}));
}
