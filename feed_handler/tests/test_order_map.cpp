#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <unordered_map>

#include "book/order_map.h"

using namespace book;

TEST(OrderMapTest, CapacityIsPowerOfTwo) {
    OrderMap map(1000);
    EXPECT_EQ(map.capacity(), 1024u);
}

TEST(OrderMapTest, InsertAndFind) {
    OrderMap map(64);

    EXPECT_TRUE(map.insert(4567, 1));
    EXPECT_TRUE(map.insert(4568, 2));

    EXPECT_EQ(map.find(4567), 1u);
    EXPECT_EQ(map.find(4568), 2u);
    EXPECT_EQ(map.find(9999), OrderMap::NOT_FOUND);
    EXPECT_EQ(map.size(), 2u);
}

TEST(OrderMapTest, RejectsDuplicateAndZeroKeys) {
    OrderMap map(64);

    EXPECT_TRUE(map.insert(1, 10));
    EXPECT_FALSE(map.insert(1, 20));
    EXPECT_EQ(map.find(1), 10u);

    EXPECT_FALSE(map.insert(0, 5));
    EXPECT_EQ(map.find(0), OrderMap::NOT_FOUND);
}

TEST(OrderMapTest, EraseRemovesOnlyThatKey) {
    OrderMap map(64);
    map.insert(1, 10);
    map.insert(2, 20);

    EXPECT_TRUE(map.erase(1));
    EXPECT_FALSE(map.erase(1));
    EXPECT_EQ(map.find(1), OrderMap::NOT_FOUND);
    EXPECT_EQ(map.find(2), 20u);
    EXPECT_EQ(map.size(), 1u);
}

TEST(OrderMapTest, RefusesInsertWhenFull) {
    OrderMap map(16);

    // One slot is always kept empty so lookups of missing keys stop.
    for (uint64_t key = 1; key <= 15; ++key) {
        EXPECT_TRUE(map.insert(key, static_cast<uint32_t>(key)));
    }
    EXPECT_FALSE(map.insert(100, 100));
}

TEST(OrderMapTest, EraseKeepsCollidingKeysFindable) {
    // A tiny map forces long probe chains and wrap-around.
    OrderMap map(16);

    for (uint64_t key = 1; key <= 12; ++key) {
        ASSERT_TRUE(map.insert(key * 16, static_cast<uint32_t>(key)));
    }

    for (uint64_t key = 1; key <= 12; key += 2) {
        ASSERT_TRUE(map.erase(key * 16));
    }

    for (uint64_t key = 1; key <= 12; ++key) {
        uint32_t expected = (key % 2 == 1) ? OrderMap::NOT_FOUND : static_cast<uint32_t>(key);
        EXPECT_EQ(map.find(key * 16), expected) << "key " << key * 16;
    }
}

TEST(OrderMapTest, MatchesUnorderedMapUnderRandomOperations) {
    // Do a million random inserts/erases on both maps; they must agree.
    OrderMap map(1 << 12);
    std::unordered_map<uint64_t, uint32_t> expected;
    std::mt19937_64 rng(42);

    for (int step = 0; step < 1'000'000; ++step) {
        uint64_t key = rng() % 3000 + 1;
        auto value = static_cast<uint32_t>(rng());

        if (rng() % 2 == 0) {
            bool inserted = expected.emplace(key, value).second;
            ASSERT_EQ(map.insert(key, value), inserted);
        } else {
            bool erased = expected.erase(key) == 1;
            ASSERT_EQ(map.erase(key), erased);
        }
    }

    ASSERT_EQ(map.size(), expected.size());
    for (uint64_t key = 1; key <= 3000; ++key) {
        auto it = expected.find(key);
        uint32_t want = (it == expected.end()) ? OrderMap::NOT_FOUND : it->second;
        ASSERT_EQ(map.find(key), want) << "key " << key;
    }
}

TEST(OrderMapTest, ClearEmptiesMap) {
    OrderMap map(64);
    map.insert(5, 1);
    map.clear();

    EXPECT_EQ(map.size(), 0u);
    EXPECT_EQ(map.find(5), OrderMap::NOT_FOUND);
    EXPECT_TRUE(map.insert(5, 2));
}
