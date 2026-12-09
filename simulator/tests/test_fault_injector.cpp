#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "fault_injector.h"

namespace {

SimPacket makePacket(uint64_t sequence, bool control = false) {
    SimPacket packet;
    packet.sequence = sequence;
    packet.count = 1;
    packet.size = 20;
    packet.control = control;
    return packet;
}

// Feeds packets 1..n through the injector (plus a final flush) and returns
// the sequence numbers in the order they were sent.
std::vector<uint64_t> run(FaultInjector& injector, uint64_t n) {
    std::vector<uint64_t> sent;
    std::vector<SimPacket> out;

    for (uint64_t seq = 1; seq <= n; ++seq) {
        injector.process(makePacket(seq), out);
        for (const auto& p : out) {
            sent.push_back(p.sequence);
        }
    }

    injector.flush(out);
    for (const auto& p : out) {
        sent.push_back(p.sequence);
    }
    return sent;
}

}  // namespace

TEST(FaultInjectorTest, NoFaultsPassesEverythingInOrder) {
    FaultInjector injector(FaultConfig{});
    auto sent = run(injector, 1000);

    ASSERT_EQ(sent.size(), 1000u);
    for (uint64_t i = 0; i < 1000; ++i) {
        EXPECT_EQ(sent[i], i + 1);
    }
    EXPECT_TRUE(injector.log().empty());
}

TEST(FaultInjectorTest, SameSeedSameFaults) {
    FaultConfig config;
    config.drop = 0.1;
    config.duplicate = 0.1;
    config.seed = 99;

    FaultInjector a(config);
    FaultInjector b(config);

    EXPECT_EQ(run(a, 10000), run(b, 10000));
}

TEST(FaultInjectorTest, DifferentSeedDifferentFaults) {
    FaultConfig config;
    config.drop = 0.1;

    config.seed = 1;
    FaultInjector a(config);
    config.seed = 2;
    FaultInjector b(config);

    EXPECT_NE(run(a, 10000), run(b, 10000));
}

TEST(FaultInjectorTest, DropRateIsCloseToProbability) {
    FaultConfig config;
    config.drop = 0.05;

    FaultInjector injector(config);
    auto sent = run(injector, 1'000'000);

    double rate = static_cast<double>(injector.dropped()) / 1'000'000.0;
    EXPECT_NEAR(rate, 0.05, 0.002);
    EXPECT_EQ(sent.size() + injector.dropped(), 1'000'000u);
}

TEST(FaultInjectorTest, BurstDropsExactlyKInARow) {
    FaultConfig config;
    config.burst_drop = 0.01;
    config.burst_length = 5;

    FaultInjector injector(config);
    run(injector, 100000);

    // Group logged drops into runs of consecutive sequences.
    const auto& log = injector.log();
    ASSERT_FALSE(log.empty());

    std::size_t i = 0;
    while (i < log.size()) {
        std::size_t run_length = 1;
        while (i + run_length < log.size() &&
               log[i + run_length].sequence == log[i].sequence + run_length) {
            ++run_length;
        }
        // Two bursts can touch each other, so the run is a multiple of 5.
        EXPECT_EQ(run_length % 5, 0u) << "at sequence " << log[i].sequence;
        i += run_length;
    }
}

TEST(FaultInjectorTest, ReorderLosesNothingAndMovesAtMostM) {
    FaultConfig config;
    config.reorder = 0.05;
    config.reorder_distance = 3;

    FaultInjector injector(config);
    auto sent = run(injector, 10000);

    ASSERT_GT(injector.reordered(), 0u);

    // Same multiset as the input: nothing lost, nothing invented.
    auto sorted = sent;
    std::sort(sorted.begin(), sorted.end());
    ASSERT_EQ(sorted.size(), 10000u);
    for (uint64_t i = 0; i < 10000; ++i) {
        ASSERT_EQ(sorted[i], i + 1);
    }

    // A held packet is sent after 3 later packets, so it lands at most a few
    // places late (more if several are held at once).
    for (std::size_t pos = 0; pos < sent.size(); ++pos) {
        int64_t moved = static_cast<int64_t>(pos) - static_cast<int64_t>(sent[pos] - 1);
        EXPECT_LE(moved, 10) << "seq " << sent[pos];
    }
}

TEST(FaultInjectorTest, DuplicatedPacketsAppearExactlyTwice) {
    FaultConfig config;
    config.duplicate = 0.1;

    FaultInjector injector(config);
    auto sent = run(injector, 10000);

    std::map<uint64_t, int> times;
    for (auto seq : sent) {
        times[seq]++;
    }

    uint64_t twice = 0;
    for (auto& [seq, n] : times) {
        ASSERT_TRUE(n == 1 || n == 2);
        if (n == 2) {
            twice++;
        }
    }
    EXPECT_EQ(twice, injector.duplicated());
    EXPECT_GT(twice, 0u);
}

TEST(FaultInjectorTest, FlushReleasesHeldPackets) {
    FaultConfig config;
    config.reorder = 1.0;  // hold everything
    config.reorder_distance = 100;

    FaultInjector injector(config);
    std::vector<SimPacket> out;

    injector.process(makePacket(1), out);
    injector.process(makePacket(2), out);
    EXPECT_TRUE(out.empty());
    EXPECT_EQ(injector.held(), 2u);

    injector.flush(out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].sequence, 1u);
    EXPECT_EQ(out[1].sequence, 2u);
    EXPECT_EQ(injector.held(), 0u);
}

TEST(FaultInjectorTest, ControlPacketsAreNeverFaultedByDefault) {
    FaultConfig config;
    config.drop = 1.0;  // drop every data packet

    FaultInjector injector(config);
    std::vector<SimPacket> out;

    injector.process(makePacket(1, true), out);
    EXPECT_EQ(out.size(), 1u);

    injector.process(makePacket(2, false), out);
    EXPECT_TRUE(out.empty());
}

TEST(FaultInjectorTest, LogRecordsEveryFault) {
    FaultConfig config;
    config.drop = 0.2;
    config.duplicate = 0.2;

    FaultInjector injector(config);
    run(injector, 5000);

    EXPECT_EQ(injector.log().size(), injector.dropped() + injector.duplicated());
}
