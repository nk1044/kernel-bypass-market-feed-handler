// Proves the hot path (parser + fast book) never allocates heap memory.
//
// This file replaces the global operator new/delete with versions that count
// calls. It is built as its OWN test program (alloc_tests), so the counting
// does not affect the other tests.

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <vector>

#include "book/fast_book.h"
#include "itch/itch_parser.h"
#include "itch_builder.h"

namespace {
std::atomic<uint64_t> g_allocations{0};
}

void* operator new(std::size_t size) {
    g_allocations++;
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace t = test_itch;

namespace {

void applyMessage(book::FastBook& book, const t::Bytes& msg) {
    itch::parseMessage(msg.data(), static_cast<uint16_t>(msg.size()), book);
}

}  // namespace

TEST(NoAllocTest, ParserAndFastBookDoNotAllocate) {
    // --- set-up: allocations are allowed here ---
    book::FastBook book(1 << 16);

    // Stock directory messages come before trading and reserve level memory
    // on purpose, so they belong to set-up.
    applyMessage(book, t::stockDirectory(1, "AAPL"));
    applyMessage(book, t::stockDirectory(2, "MSFT"));

    std::vector<t::Bytes> messages;

    // A realistic mix: adds on both sides, executes, cancels, replaces, deletes.
    for (uint64_t ref = 1; ref <= 20'000; ++ref) {
        auto locate = static_cast<uint16_t>(ref % 2 + 1);
        char side = (ref % 4 < 2) ? 'B' : 'S';
        uint32_t price = side == 'B' ? static_cast<uint32_t>(1'000'000 - ref % 40 * 100)
                                     : static_cast<uint32_t>(1'010'000 + ref % 40 * 100);
        messages.push_back(t::addOrder(locate, ref, side, 300, price));
        messages.push_back(t::orderExecuted(locate, ref, 100));
        messages.push_back(t::orderCancel(locate, ref, 50));
        messages.push_back(t::orderReplace(locate, ref, ref + 1'000'000, 200, price));
        messages.push_back(t::orderDelete(locate, ref + 1'000'000));
    }

    // --- measured part: must not allocate ---
    uint64_t before = g_allocations.load();

    for (const auto& msg : messages) {
        applyMessage(book, msg);
    }

    uint64_t after = g_allocations.load();

    EXPECT_EQ(after - before, 0u) << "the hot path allocated memory";
    EXPECT_EQ(book.liveOrders(), 0u);
    EXPECT_EQ(book.stats().unknown_order, 0u);
}

TEST(NoAllocTest, CounterWorks) {
    // Sanity check that the counting operator new is really in use.
    // A direct call to operator new can't be optimised away (a new-expression can).
    uint64_t before = g_allocations.load();
    void* p = ::operator new(16);
    ::operator delete(p);
    EXPECT_EQ(g_allocations.load() - before, 1u);
}
