#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "common/itch_file_reader.h"
#include "history.h"
#include "moldudp/moldudp64.h"
#include "moldudp/packet_builder.h"
#include "packer.h"
#include "synthetic_file.h"

using namespace moldudp;

namespace {

const Session kSession = makeSession("TEST");

struct Packed {
    PacketInfo info;
    std::vector<std::vector<uint8_t>> messages;
    std::size_t size;
};

// Runs the packer to the end and decodes every packet it made.
std::vector<Packed> packAll(const ItchFileReader& reader, PackerConfig config, History* history = nullptr) {
    Packer packer(reader, kSession, config, history);
    PacketBuilder builder;
    PacketInfo info;
    std::vector<Packed> packets;

    while (packer.next(builder, info)) {
        PacketView view;
        EXPECT_EQ(decodePacket(builder.data(), builder.size(), view), DecodeStatus::Ok);
        EXPECT_EQ(view.sequence, info.first_sequence);
        EXPECT_EQ(view.count, info.count);

        Packed p{info, {}, builder.size()};
        std::size_t offset = 0;
        MessageView msg;
        while (view.next(offset, msg)) {
            p.messages.emplace_back(msg.data, msg.data + msg.length);
        }
        packets.push_back(p);
    }

    EXPECT_FALSE(packer.failed()) << packer.error();
    return packets;
}

}  // namespace

TEST(PackerTest, EveryMessageOnceInOrderWithContinuousSequences) {
    SyntheticFile file(5000);
    ItchFileReader reader(file.path());

    auto packets = packAll(reader, PackerConfig{});

    uint64_t expected_seq = 1;
    for (const auto& p : packets) {
        ASSERT_EQ(p.info.first_sequence, expected_seq);
        for (const auto& msg : p.messages) {
            ASSERT_EQ(msg, file.message(expected_seq).bytes) << "seq " << expected_seq;
            ++expected_seq;
        }
    }
    EXPECT_EQ(expected_seq - 1, file.count());
}

TEST(PackerTest, NoPacketOverSizeLimit) {
    SyntheticFile file(5000);
    ItchFileReader reader(file.path());

    for (const auto& p : packAll(reader, PackerConfig{})) {
        EXPECT_LE(p.size, MAX_PACKET_SIZE);
    }
}

TEST(PackerTest, MaxModeFillsPackets) {
    SyntheticFile file(5000);
    ItchFileReader reader(file.path());

    auto packets = packAll(reader, PackerConfig{});

    // Messages are 12..50 bytes, so a full packet holds dozens of them.
    EXPECT_GT(packets.front().info.count, 25);
}

TEST(PackerTest, RespectsMaxMessagesPerPacket) {
    SyntheticFile file(1000);
    ItchFileReader reader(file.path());

    PackerConfig config;
    config.max_messages_per_packet = 7;

    auto packets = packAll(reader, config);
    for (const auto& p : packets) {
        EXPECT_LE(p.info.count, 7);
    }
    EXPECT_EQ(packets.size(), (1000 + 6) / 7);
}

TEST(PackerTest, TimedModeOnlyGroupsSameTimestamp) {
    // 5 messages share each timestamp.
    SyntheticFile file(1000, 1000, 5);
    ItchFileReader reader(file.path());

    PackerConfig config;
    config.timed = true;
    config.batch_window_ns = 0;

    auto packets = packAll(reader, config);
    for (const auto& p : packets) {
        EXPECT_EQ(p.info.count, 5);
        EXPECT_EQ(p.info.first_timestamp, file.message(p.info.first_sequence).timestamp);
    }
}

TEST(PackerTest, TimedModeBatchWindowAllowsSpread) {
    // Every message has a new timestamp, 1000 ns apart.
    SyntheticFile file(1000, 1000, 1);
    ItchFileReader reader(file.path());

    PackerConfig config;
    config.timed = true;
    config.batch_window_ns = 2500;  // first + 2 more messages fit the window

    for (const auto& p : packAll(reader, config)) {
        EXPECT_LE(p.info.count, 3);
        uint64_t first_ts = file.message(p.info.first_sequence).timestamp;
        uint64_t last_ts = file.message(p.info.first_sequence + p.info.count - 1).timestamp;
        EXPECT_LE(last_ts - first_ts, 2500u);
    }
}

TEST(PackerTest, ReportsFileOffsetOfFirstMessage) {
    SyntheticFile file(500);
    ItchFileReader reader(file.path());

    for (const auto& p : packAll(reader, PackerConfig{})) {
        EXPECT_EQ(p.info.file_offset, file.message(p.info.first_sequence).offset);
    }
}

TEST(PackerTest, StopsAtMessageLimit) {
    SyntheticFile file(1000);
    ItchFileReader reader(file.path());

    PackerConfig config;
    config.limit_messages = 123;

    std::size_t total = 0;
    for (const auto& p : packAll(reader, config)) {
        total += p.info.count;
    }
    EXPECT_EQ(total, 123u);
}

TEST(PackerTest, EmptyFileGivesNoPackets) {
    SyntheticFile file(0);
    ItchFileReader reader(file.path());

    EXPECT_TRUE(packAll(reader, PackerConfig{}).empty());
}
