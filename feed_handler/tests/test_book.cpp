// Order book tests. They are TYPED tests: every test runs against each book
// implementation listed in BookTypes, so both books must behave the same.

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "book/fast_book.h"
#include "book/reference_book.h"
#include "itch/itch_parser.h"
#include "itch_builder.h"

using namespace book;
namespace t = test_itch;

template <typename BookType>
class BookTest : public ::testing::Test {
protected:
    BookType book;

    void apply(const t::Bytes& msg) {
        auto status = itch::parseMessage(msg.data(), static_cast<uint16_t>(msg.size()), book);
        ASSERT_EQ(status, itch::ParseStatus::Ok);
    }

    std::vector<Level> top(uint16_t locate, Side side, std::size_t depth = 10) {
        std::vector<Level> out;
        book.topLevels(locate, side, depth, out);
        return out;
    }
};

using BookTypes = ::testing::Types<ReferenceBook, FastBook>;
TYPED_TEST_SUITE(BookTest, BookTypes);

constexpr uint16_t AAPL = 13;
constexpr uint16_t MSFT = 14;

TYPED_TEST(BookTest, EmptyBookHasNoBestPrices) {
    EXPECT_EQ(this->book.bestBid(AAPL).shares, 0u);
    EXPECT_EQ(this->book.bestAsk(AAPL).shares, 0u);
    EXPECT_EQ(this->book.liveOrders(), 0u);
}

TYPED_TEST(BookTest, AddCreatesLevels) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 2, 'S', 200, 1010000));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 100}));
    EXPECT_EQ(this->book.bestAsk(AAPL), (Level{1010000, 200}));
    EXPECT_EQ(this->book.liveOrders(), 2u);
}

TYPED_TEST(BookTest, OrdersAtSamePriceShareOneLevel) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 2, 'B', 50, 1000000));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 150}));
    EXPECT_EQ(this->book.levelCount(AAPL, Side::Buy), 1u);
}

TYPED_TEST(BookTest, BestBidIsHighestAndBestAskIsLowest) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 990000));
    this->apply(t::addOrder(AAPL, 2, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 3, 'B', 100, 980000));
    this->apply(t::addOrder(AAPL, 4, 'S', 100, 1030000));
    this->apply(t::addOrder(AAPL, 5, 'S', 100, 1010000));
    this->apply(t::addOrder(AAPL, 6, 'S', 100, 1020000));

    EXPECT_EQ(this->book.bestBid(AAPL).price, 1000000u);
    EXPECT_EQ(this->book.bestAsk(AAPL).price, 1010000u);

    auto bids = this->top(AAPL, Side::Buy);
    ASSERT_EQ(bids.size(), 3u);
    EXPECT_EQ(bids[0].price, 1000000u);
    EXPECT_EQ(bids[1].price, 990000u);
    EXPECT_EQ(bids[2].price, 980000u);

    auto asks = this->top(AAPL, Side::Sell);
    ASSERT_EQ(asks.size(), 3u);
    EXPECT_EQ(asks[0].price, 1010000u);
    EXPECT_EQ(asks[1].price, 1020000u);
    EXPECT_EQ(asks[2].price, 1030000u);
}

TYPED_TEST(BookTest, TopLevelsRespectsDepth) {
    for (uint32_t i = 0; i < 20; ++i) {
        this->apply(t::addOrder(AAPL, i + 1, 'B', 100, 1000000 - i * 100));
    }

    EXPECT_EQ(this->top(AAPL, Side::Buy, 5).size(), 5u);
    EXPECT_EQ(this->top(AAPL, Side::Buy, 50).size(), 20u);
}

TYPED_TEST(BookTest, BooksAreSeparatePerStock) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(MSFT, 2, 'B', 300, 2000000));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 100}));
    EXPECT_EQ(this->book.bestBid(MSFT), (Level{2000000, 300}));
}

TYPED_TEST(BookTest, PartialExecuteReducesOrderAndLevel) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::orderExecuted(AAPL, 1, 40));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 60}));
    EXPECT_EQ(this->book.liveOrders(), 1u);
}

TYPED_TEST(BookTest, FullExecuteRemovesOrderAndLevel) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 2, 'B', 100, 990000));
    this->apply(t::orderExecuted(AAPL, 1, 100));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{990000, 100}));
    EXPECT_EQ(this->book.liveOrders(), 1u);
    EXPECT_EQ(this->book.levelCount(AAPL, Side::Buy), 1u);
}

TYPED_TEST(BookTest, ExecuteWithPriceUsesStoredPrice) {
    this->apply(t::addOrder(AAPL, 1, 'S', 100, 1010000));
    // Trade printed at a different price, but the shares leave the 101.00 level.
    this->apply(t::orderExecutedWithPrice(AAPL, 1, 30, 1005000));

    EXPECT_EQ(this->book.bestAsk(AAPL), (Level{1010000, 70}));
}

TYPED_TEST(BookTest, CancelReducesShares) {
    this->apply(t::addOrder(AAPL, 1, 'S', 200, 1010000));
    this->apply(t::orderCancel(AAPL, 1, 50));

    EXPECT_EQ(this->book.bestAsk(AAPL), (Level{1010000, 150}));
}

TYPED_TEST(BookTest, CancelAllSharesRemovesOrder) {
    this->apply(t::addOrder(AAPL, 1, 'S', 200, 1010000));
    this->apply(t::orderCancel(AAPL, 1, 200));

    EXPECT_EQ(this->book.bestAsk(AAPL).shares, 0u);
    EXPECT_EQ(this->book.liveOrders(), 0u);
}

TYPED_TEST(BookTest, DeleteRemovesOnlyThatOrder) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 2, 'B', 50, 1000000));
    this->apply(t::orderDelete(AAPL, 1));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 50}));
    EXPECT_EQ(this->book.liveOrders(), 1u);
}

TYPED_TEST(BookTest, ReplaceMovesOrderToNewPriceAndRef) {
    this->apply(t::addOrder(AAPL, 1, 'S', 200, 1010000));
    this->apply(t::orderReplace(AAPL, 1, 99, 150, 1005000));

    EXPECT_EQ(this->book.bestAsk(AAPL), (Level{1005000, 150}));
    EXPECT_EQ(this->book.levelCount(AAPL, Side::Sell), 1u);

    // The old reference is gone; the new one works.
    this->apply(t::orderDelete(AAPL, 1));
    EXPECT_EQ(this->book.stats().unknown_order, 1u);

    this->apply(t::orderExecuted(AAPL, 99, 150));
    EXPECT_EQ(this->book.liveOrders(), 0u);
}

TYPED_TEST(BookTest, ReplaceKeepsSide) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::orderReplace(AAPL, 1, 2, 100, 1001000));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1001000, 100}));
    EXPECT_EQ(this->book.bestAsk(AAPL).shares, 0u);
}

TYPED_TEST(BookTest, UnknownOrdersAreCountedNotApplied) {
    this->apply(t::orderExecuted(AAPL, 42, 10));
    this->apply(t::orderCancel(AAPL, 42, 10));
    this->apply(t::orderDelete(AAPL, 42));
    this->apply(t::orderReplace(AAPL, 42, 43, 10, 1000000));

    EXPECT_EQ(this->book.stats().unknown_order, 4u);
    EXPECT_EQ(this->book.liveOrders(), 0u);
}

TYPED_TEST(BookTest, DuplicateAddIsIgnored) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(AAPL, 1, 'B', 500, 1000000));

    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 100}));
    EXPECT_EQ(this->book.stats().duplicate_add, 1u);
}

TYPED_TEST(BookTest, OverfillIsClampedAndCounted) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::orderExecuted(AAPL, 1, 150));

    EXPECT_EQ(this->book.bestBid(AAPL).shares, 0u);
    EXPECT_EQ(this->book.liveOrders(), 0u);
    EXPECT_EQ(this->book.stats().overfill, 1u);
}

TYPED_TEST(BookTest, ClearEmptiesEverything) {
    this->apply(t::addOrder(AAPL, 1, 'B', 100, 1000000));
    this->apply(t::addOrder(MSFT, 2, 'S', 100, 2000000));
    this->book.clear();

    EXPECT_EQ(this->book.liveOrders(), 0u);
    EXPECT_EQ(this->book.bestBid(AAPL).shares, 0u);
    EXPECT_EQ(this->book.bestAsk(MSFT).shares, 0u);

    // Reference numbers can be reused after a clear.
    this->apply(t::addOrder(AAPL, 1, 'B', 10, 1000000));
    EXPECT_EQ(this->book.bestBid(AAPL), (Level{1000000, 10}));
}

TYPED_TEST(BookTest, ManyOrdersAddedAndRemoved) {
    for (uint64_t ref = 1; ref <= 1000; ++ref) {
        char side = (ref % 2 == 0) ? 'B' : 'S';
        uint32_t price = side == 'B' ? static_cast<uint32_t>(1000000 - ref % 50)
                                     : static_cast<uint32_t>(1000100 + ref % 50);
        this->apply(t::addOrder(AAPL, ref, side, 100, price));
    }

    EXPECT_EQ(this->book.liveOrders(), 1000u);

    for (uint64_t ref = 1; ref <= 1000; ++ref) {
        this->apply(t::orderDelete(AAPL, ref));
    }

    EXPECT_EQ(this->book.liveOrders(), 0u);
    EXPECT_EQ(this->book.levelCount(AAPL, Side::Buy), 0u);
    EXPECT_EQ(this->book.levelCount(AAPL, Side::Sell), 0u);
}

// ---------------------------------------------------------------------------
// Fast-book-only behaviour
// ---------------------------------------------------------------------------

TEST(FastBookTest, CountsAddsWhenPoolIsFull) {
    FastBook book(2);
    auto a = t::addOrder(AAPL, 1, 'B', 1, 100);
    auto b = t::addOrder(AAPL, 2, 'B', 1, 100);
    auto c = t::addOrder(AAPL, 3, 'B', 1, 100);

    itch::parseMessage(a.data(), static_cast<uint16_t>(a.size()), book);
    itch::parseMessage(b.data(), static_cast<uint16_t>(b.size()), book);
    itch::parseMessage(c.data(), static_cast<uint16_t>(c.size()), book);

    EXPECT_EQ(book.liveOrders(), 2u);
    EXPECT_EQ(book.poolFull(), 1u);
    EXPECT_EQ(book.bestBid(AAPL), (Level{100, 2}));
}

TEST(FastBookTest, StockDirectoryReservesLevels) {
    FastBook book;
    auto dir = t::stockDirectory(AAPL, "AAPL");
    itch::parseMessage(dir.data(), static_cast<uint16_t>(dir.size()), book);

    for (uint32_t i = 0; i < FastBook::LEVELS_RESERVED_PER_SIDE; ++i) {
        auto add = t::addOrder(AAPL, i + 1, 'B', 1, 1000 + i);
        itch::parseMessage(add.data(), static_cast<uint16_t>(add.size()), book);
    }

    EXPECT_EQ(book.levelGrowths(), 0u);
}
