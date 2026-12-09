#pragma once

#include <cstddef>
#include <cstdint>

namespace book {

// One price level: all resting orders on one side at one price.
struct Level {
    uint32_t price = 0;   // Price(4), e.g. 1824500 = $182.45
    uint64_t shares = 0;  // total shares of all orders at this price

    bool operator==(const Level& other) const {
        return price == other.price && shares == other.shares;
    }
};

enum class Side : uint8_t {
    Buy,
    Sell
};

// Stock Locate is a 2-byte number, so there are at most 65536 books.
constexpr std::size_t MAX_STOCKS = 65536;

// Counters every book keeps, to spot bad input or bugs.
struct BookStats {
    uint64_t adds = 0;
    uint64_t executes = 0;
    uint64_t cancels = 0;
    uint64_t deletes = 0;
    uint64_t replaces = 0;
    uint64_t unknown_order = 0;  // message referred to an order we don't have
    uint64_t duplicate_add = 0;  // add with a reference number already live
    uint64_t overfill = 0;       // executed/cancelled more shares than left
};

}  // namespace book
