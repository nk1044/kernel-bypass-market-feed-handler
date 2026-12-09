#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

#include "book/book_types.h"
#include "itch/itch_parser.h"

namespace book {

// The reference order book: slow, simple, obviously correct.
//
// It uses standard containers (hash map of orders, sorted map of levels) and
// is never optimised. Its only job is to be the "ground truth" that the fast
// book is compared against (see the book_compare program).
class ReferenceBook : public itch::NullHandler {
public:
    ReferenceBook();

    // ITCH handler methods (called by itch::parseMessage)
    void onAdd(const itch::AddOrder& m);
    void onExecute(const itch::OrderExecuted& m);
    void onCancel(const itch::OrderCancel& m);
    void onDelete(const itch::OrderDelete& m);
    void onReplace(const itch::OrderReplace& m);

    // Queries
    Level bestBid(uint16_t locate) const;   // shares == 0 means no bids
    Level bestAsk(uint16_t locate) const;   // shares == 0 means no asks

    // Best `depth` levels of one side, best first.
    void topLevels(uint16_t locate, Side side, std::size_t depth, std::vector<Level>& out) const;

    std::size_t liveOrders() const { return orders_.size(); }
    std::size_t levelCount(uint16_t locate, Side side) const;
    const BookStats& stats() const { return stats_; }

    // Removes every order and level.
    void clear();

private:
    struct Order {
        uint16_t locate;
        Side side;
        uint32_t price;
        uint32_t shares;
    };

    struct StockBook {
        // Bids: highest price first. Asks: lowest price first.
        // So begin() is always the best level.
        std::map<uint32_t, uint64_t, std::greater<uint32_t>> bids;
        std::map<uint32_t, uint64_t> asks;
    };

    void addOrder(uint64_t ref, uint16_t locate, Side side, uint32_t price, uint32_t shares);
    void reduceOrder(uint64_t ref, uint32_t shares);
    void removeOrder(uint64_t ref);
    void changeLevel(const Order& order, int64_t delta);

    std::unordered_map<uint64_t, Order> orders_;
    std::vector<StockBook> books_;
    BookStats stats_;
};

}  // namespace book
