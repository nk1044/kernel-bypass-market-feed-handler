#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <thread>

#include "common/itch_file_reader.h"
#include "history.h"
#include "moldudp/packet_builder.h"
#include "packer.h"
#include "synthetic_file.h"

namespace {

// Packs the whole file (recording history) and publishes after each packet,
// exactly like the simulator's main loop.
void packAndPublish(const ItchFileReader& reader, History& history) {
    Packer packer(reader, moldudp::makeSession("TEST"), PackerConfig{}, &history);
    moldudp::PacketBuilder builder;
    PacketInfo info;

    while (packer.next(builder, info)) {
        history.publish(info.first_sequence + info.count - 1);
    }
}

}  // namespace

TEST(HistoryTest, FindsEverySequence) {
    SyntheticFile file(3000);
    ItchFileReader reader(file.path());
    History history(reader);

    packAndPublish(reader, history);
    ASSERT_EQ(history.highestSequence(), 3000u);

    for (uint64_t seq = 1; seq <= 3000; ++seq) {
        uint64_t offset = 0;
        ASSERT_TRUE(history.find(seq, offset)) << "seq " << seq;
        ASSERT_EQ(offset, file.message(seq).offset) << "seq " << seq;
    }
}

TEST(HistoryTest, FirstAndLastMessage) {
    SyntheticFile file(130);
    ItchFileReader reader(file.path());
    History history(reader);
    packAndPublish(reader, history);

    uint64_t offset = 99;
    ASSERT_TRUE(history.find(1, offset));
    EXPECT_EQ(offset, 0u);

    ASSERT_TRUE(history.find(130, offset));
    EXPECT_EQ(offset, file.message(130).offset);
}

TEST(HistoryTest, UnpublishedSequencesAreNotFound) {
    SyntheticFile file(200);
    ItchFileReader reader(file.path());
    History history(reader);

    for (uint64_t seq = 1; seq <= 100; ++seq) {
        history.recordMessage(seq, file.message(seq).offset);
    }
    history.publish(100);

    uint64_t offset = 0;
    EXPECT_TRUE(history.find(100, offset));
    EXPECT_FALSE(history.find(101, offset));
    EXPECT_FALSE(history.find(0, offset));
}

TEST(HistoryTest, ReaderThreadSeesConsistentData) {
    // One thread packs and publishes while another keeps looking up the
    // newest published message. Every lookup must return the right offset.
    SyntheticFile file(20000);
    ItchFileReader reader(file.path());
    History history(reader);

    std::atomic<bool> done{false};
    std::atomic<uint64_t> bad{0};

    std::thread lookup([&] {
        while (!done.load()) {
            uint64_t seq = history.highestSequence();
            uint64_t offset = 0;
            if (seq > 0 && (!history.find(seq, offset) || offset != file.message(seq).offset)) {
                bad++;
            }
        }
    });

    packAndPublish(reader, history);
    done = true;
    lookup.join();

    EXPECT_EQ(bad.load(), 0u);
}
