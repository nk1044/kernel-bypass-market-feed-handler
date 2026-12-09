#include <gtest/gtest.h>

#include <cstdint>

#include "common/clock.h"
#include "pacer.h"

// ITCH times used below (ns since midnight).
constexpr uint64_t T_0930 = 34'200'000'000'000ULL;
constexpr uint64_t ONE_MS = 1'000'000;

TEST(PacerTest, MaxModeAlwaysSendsImmediately) {
    Pacer pacer(PacerConfig{});
    pacer.start(5000, T_0930);

    EXPECT_EQ(pacer.targetTime(T_0930, 0), 0u);
    EXPECT_EQ(pacer.targetTime(T_0930 + 3600 * 1'000'000'000ULL, 0), 0u);
    EXPECT_FALSE(pacer.isTimed());
}

TEST(PacerTest, RealtimeKeepsOriginalGaps) {
    PacerConfig config;
    config.mode = PaceMode::Realtime;
    config.speed = 99.0;  // ignored in realtime mode

    Pacer pacer(config);
    const uint64_t start = 1'000'000'000;
    pacer.start(start, T_0930);

    EXPECT_EQ(pacer.targetTime(T_0930, 0), start);
    EXPECT_EQ(pacer.targetTime(T_0930 + 5 * ONE_MS, 0), start + 5 * ONE_MS);
    EXPECT_EQ(pacer.targetTime(T_0930 + 60'000 * ONE_MS, 0), start + 60'000 * ONE_MS);
}

TEST(PacerTest, ScaledDividesGapsBySpeed) {
    PacerConfig config;
    config.mode = PaceMode::Scaled;
    config.speed = 10.0;

    Pacer pacer(config);
    pacer.start(0, T_0930);

    EXPECT_EQ(pacer.targetTime(T_0930 + 10 * ONE_MS, 0), 1 * ONE_MS);
    EXPECT_EQ(pacer.targetTime(T_0930 + 1000 * ONE_MS, 0), 100 * ONE_MS);
}

TEST(PacerTest, TargetsDoNotDrift) {
    // Many tiny steps must still land exactly on start + total / speed.
    PacerConfig config;
    config.mode = PaceMode::Scaled;
    config.speed = 3.0;

    Pacer pacer(config);
    pacer.start(0, 0);

    uint64_t target = 0;
    for (uint64_t ts = 0; ts <= 3'000'000; ts += 3) {
        target = pacer.targetTime(ts, 0);
    }
    EXPECT_EQ(target, 1'000'000u);
}

TEST(PacerTest, WindowFastForwardsThenPaces) {
    PacerConfig config;
    config.mode = PaceMode::Window;
    config.speed = 2.0;
    config.window_start = T_0930;
    config.window_end = T_0930 + 1000 * ONE_MS;

    Pacer pacer(config);
    pacer.start(0, 0);

    // Before the window: send at once.
    EXPECT_EQ(pacer.targetTime(T_0930 - 1, 111), 0u);

    // First message in the window starts the paced clock at "now" = 7000.
    EXPECT_EQ(pacer.targetTime(T_0930, 7000), 7000u);
    EXPECT_EQ(pacer.targetTime(T_0930 + 100 * ONE_MS, 99999), 7000 + 50 * ONE_MS);
}

TEST(PacerTest, WindowEndStopsReplay) {
    PacerConfig config;
    config.mode = PaceMode::Window;
    config.window_start = T_0930;
    config.window_end = T_0930 + ONE_MS;

    Pacer pacer(config);
    EXPECT_FALSE(pacer.pastWindowEnd(T_0930));
    EXPECT_FALSE(pacer.pastWindowEnd(T_0930 + ONE_MS));
    EXPECT_TRUE(pacer.pastWindowEnd(T_0930 + ONE_MS + 1));
}

TEST(PacerTest, WaitUntilIsPreciseAndCountsLateness) {
    PacerConfig config;
    config.mode = PaceMode::Realtime;
    Pacer pacer(config);

    uint64_t target = monotonicNs() + 2 * ONE_MS;
    pacer.waitUntil(target);
    EXPECT_GE(monotonicNs(), target);

    // A target in the past is "late".
    uint64_t lateness = pacer.waitUntil(monotonicNs() - ONE_MS);
    EXPECT_GE(lateness, ONE_MS);
    EXPECT_GE(pacer.latePackets(), 1u);  // the first wait can also be late if the OS oversleeps
    EXPECT_GE(pacer.maxLatenessNs(), ONE_MS);
}
