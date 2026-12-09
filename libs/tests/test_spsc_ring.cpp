#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <thread>

#include "common/spsc_ring.h"

TEST(SpscRingTest, RejectsBadCapacity) {
    EXPECT_THROW(SpscRing<int>(0), std::invalid_argument);
    EXPECT_THROW(SpscRing<int>(3), std::invalid_argument);
    EXPECT_NO_THROW(SpscRing<int>(4));
}

TEST(SpscRingTest, PopFromEmptyFails) {
    SpscRing<int> ring(4);
    int value = 0;
    EXPECT_FALSE(ring.tryPop(value));
}

TEST(SpscRingTest, FifoOrder) {
    SpscRing<int> ring(8);
    for (int i = 0; i < 5; ++i) {
        ASSERT_TRUE(ring.tryPush(i));
    }

    for (int i = 0; i < 5; ++i) {
        int value = -1;
        ASSERT_TRUE(ring.tryPop(value));
        EXPECT_EQ(value, i);
    }
}

TEST(SpscRingTest, PushToFullFails) {
    SpscRing<int> ring(4);
    for (int i = 0; i < 4; ++i) {
        ASSERT_TRUE(ring.tryPush(i));
    }
    EXPECT_FALSE(ring.tryPush(99));
    EXPECT_EQ(ring.size(), 4u);

    int value = 0;
    ASSERT_TRUE(ring.tryPop(value));
    EXPECT_TRUE(ring.tryPush(99));
}

TEST(SpscRingTest, WrapsAroundManyTimes) {
    SpscRing<uint64_t> ring(4);
    uint64_t next_out = 0;

    for (uint64_t i = 0; i < 1000; ++i) {
        ASSERT_TRUE(ring.tryPush(i));
        if (i % 3 == 2) {
            // Drain everything every third push.
            uint64_t value = 0;
            while (ring.tryPop(value)) {
                ASSERT_EQ(value, next_out++);
            }
        }
    }
}

TEST(SpscRingTest, TwoThreadStressKeepsOrderAndLosesNothing) {
    // One producer, one consumer, 20 million items through a small ring.
    // Run under ThreadSanitizer (tsan preset) to check the memory ordering.
    constexpr uint64_t ITEMS = 20'000'000;
    SpscRing<uint64_t> ring(1024);
    std::atomic<bool> ok{true};

    std::thread consumer([&] {
        uint64_t expected = 0;
        uint64_t value = 0;
        while (expected < ITEMS) {
            if (ring.tryPop(value)) {
                if (value != expected) {
                    ok = false;
                    return;
                }
                ++expected;
            }
        }
    });

    for (uint64_t i = 0; i < ITEMS; ++i) {
        ring.push(i);
    }

    consumer.join();
    EXPECT_TRUE(ok.load());
    EXPECT_EQ(ring.size(), 0u);
}

TEST(SpscRingTest, IndexesLiveOnSeparateCacheLines) {
    // Not a behaviour test: documents the layout the design relies on.
    EXPECT_GE(sizeof(SpscRing<int>), 3 * CACHE_LINE_SIZE);
}
