#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <random>
#include <vector>

#include "book/price_levels.h"

using namespace book;

TEST(PriceLevelsTest, EmptySideHasNoBest) {
    PriceLevels bids(Side::Buy);
    EXPECT_TRUE(bids.empty());
    EXPECT_EQ(bids.best().shares, 0u);
}

TEST(PriceLevelsTest, BidsBestIsHighest) {
    PriceLevels bids(Side::Buy);
    bids.add(100, 10);
    bids.add(300, 30);
    bids.add(200, 20);

    EXPECT_EQ(bids.best(), (Level{300, 30}));

    std::vector<Level> out;
    bids.top(3, out);
    EXPECT_EQ(out, (std::vector<Level>{{300, 30}, {200, 20}, {100, 10}}));
}

TEST(PriceLevelsTest, AsksBestIsLowest) {
    PriceLevels asks(Side::Sell);
    asks.add(300, 30);
    asks.add(100, 10);
    asks.add(200, 20);

    EXPECT_EQ(asks.best(), (Level{100, 10}));

    std::vector<Level> out;
    asks.top(2, out);
    EXPECT_EQ(out, (std::vector<Level>{{100, 10}, {200, 20}}));
}

TEST(PriceLevelsTest, AddToExistingLevelSumsShares) {
    PriceLevels bids(Side::Buy);
    bids.add(100, 10);
    bids.add(100, 5);

    EXPECT_EQ(bids.size(), 1u);
    EXPECT_EQ(bids.best(), (Level{100, 15}));
}

TEST(PriceLevelsTest, RemoveReducesThenErases) {
    PriceLevels asks(Side::Sell);
    asks.add(100, 10);
    asks.add(200, 20);

    EXPECT_TRUE(asks.remove(100, 4));
    EXPECT_EQ(asks.best(), (Level{100, 6}));

    EXPECT_TRUE(asks.remove(100, 6));
    EXPECT_EQ(asks.best(), (Level{200, 20}));
    EXPECT_EQ(asks.size(), 1u);
}

TEST(PriceLevelsTest, RemoveMissingLevelFails) {
    PriceLevels bids(Side::Buy);
    bids.add(100, 10);

    EXPECT_FALSE(bids.remove(150, 1));
    EXPECT_EQ(bids.best(), (Level{100, 10}));
}

TEST(PriceLevelsTest, CountsGrowthBeyondReserve) {
    PriceLevels bids(Side::Buy);
    bids.reserve(4);

    for (uint32_t p = 1; p <= 4; ++p) {
        bids.add(p, 1);
    }
    EXPECT_EQ(bids.growCount(), 0u);

    bids.add(5, 1);
    EXPECT_EQ(bids.growCount(), 1u);
}

TEST(PriceLevelsTest, MatchesStdMapUnderRandomOperations) {
    for (Side side : {Side::Buy, Side::Sell}) {
        PriceLevels levels(side);
        std::map<uint32_t, uint64_t> expected;
        std::mt19937 rng(7);

        for (int step = 0; step < 200'000; ++step) {
            auto price = static_cast<uint32_t>(rng() % 500 + 1);
            uint64_t shares = rng() % 100 + 1;

            if (rng() % 3 != 0) {
                levels.add(price, shares);
                expected[price] += shares;
            } else {
                auto it = expected.find(price);
                bool exists = it != expected.end();
                ASSERT_EQ(levels.remove(price, shares), exists);
                if (exists) {
                    if (shares >= it->second) {
                        expected.erase(it);
                    } else {
                        it->second -= shares;
                    }
                }
            }
        }

        // Compare every level, best first.
        std::vector<Level> got;
        levels.top(expected.size() + 1, got);
        ASSERT_EQ(got.size(), expected.size());

        std::vector<Level> want;
        if (side == Side::Buy) {
            for (auto it = expected.rbegin(); it != expected.rend(); ++it) {
                want.push_back(Level{it->first, it->second});
            }
        } else {
            for (auto& [price, shares] : expected) {
                want.push_back(Level{price, shares});
            }
        }
        EXPECT_EQ(got, want);
    }
}
