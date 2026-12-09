#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <thread>

#include "common/arch/cpu.h"
#include "common/clock.h"

TEST(ClockTest, CounterNeverGoesBackwards) {
    uint64_t previous = readCounter();

    for (int i = 0; i < 100000; ++i) {
        uint64_t now = readCounter();
        ASSERT_GE(now, previous);
        previous = now;
    }
}

TEST(ClockTest, MonotonicClockNeverGoesBackwards) {
    uint64_t previous = monotonicNs();

    for (int i = 0; i < 10000; ++i) {
        uint64_t now = monotonicNs();
        ASSERT_GE(now, previous);
        previous = now;
    }
}

TEST(ClockTest, CounterFrequencyIsReasonable) {
    double frequency = counterTicksPerSecond();

    // Slowest real counter is ~1 MHz, fastest TSCs are a few GHz.
    EXPECT_GT(frequency, 1e6);
    EXPECT_LT(frequency, 1e10);
}

TEST(ClockTest, TicksToNsMatchesSleepTime) {
    counterTicksPerSecond();  // calibrate first, outside the timed part

    uint64_t start = readCounter();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    uint64_t elapsed_ns = ticksToNs(readCounter() - start);

    // Sleeps can overshoot, so only a loose check.
    EXPECT_GE(elapsed_ns, 45'000'000u);
    EXPECT_LT(elapsed_ns, 250'000'000u);
}

TEST(ClockTest, RealtimeIsAfter2020) {
    const uint64_t jan_1_2020_ns = 1'577'836'800ULL * 1'000'000'000ULL;
    EXPECT_GT(realtimeNs(), jan_1_2020_ns);
}
