#include <gtest/gtest.h>

#include <cstdint>
#include <set>

#include "book/order_pool.h"

using namespace book;

TEST(OrderPoolTest, HandsOutDistinctSlots) {
    OrderPool pool(100);
    std::set<uint32_t> seen;

    for (int i = 0; i < 100; ++i) {
        uint32_t index = pool.allocate();
        ASSERT_NE(index, OrderPool::INVALID);
        EXPECT_TRUE(seen.insert(index).second) << "slot handed out twice";
    }

    EXPECT_EQ(pool.inUse(), 100u);
}

TEST(OrderPoolTest, ReturnsInvalidWhenFull) {
    OrderPool pool(2);
    pool.allocate();
    pool.allocate();

    EXPECT_EQ(pool.allocate(), OrderPool::INVALID);
}

TEST(OrderPoolTest, ReusesReleasedSlots) {
    OrderPool pool(2);
    uint32_t a = pool.allocate();
    pool.allocate();
    pool.release(a);

    EXPECT_EQ(pool.inUse(), 1u);
    EXPECT_EQ(pool.allocate(), a);
    EXPECT_EQ(pool.allocate(), OrderPool::INVALID);
}

TEST(OrderPoolTest, StoresOrderFields) {
    OrderPool pool(4);
    uint32_t index = pool.allocate();

    pool[index] = Order{100, 1824500, 13, Side::Sell};

    EXPECT_EQ(pool[index].shares, 100u);
    EXPECT_EQ(pool[index].price, 1824500u);
    EXPECT_EQ(pool[index].locate, 13);
    EXPECT_EQ(pool[index].side, Side::Sell);
}

TEST(OrderPoolTest, ClearMakesAllSlotsFreeAgain) {
    OrderPool pool(3);
    pool.allocate();
    pool.allocate();
    pool.allocate();
    pool.clear();

    EXPECT_EQ(pool.inUse(), 0u);
    for (int i = 0; i < 3; ++i) {
        EXPECT_NE(pool.allocate(), OrderPool::INVALID);
    }
}
