#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "book/book_types.h"
#include "book/order_map.h"
#include "book/order_pool.h"
#include "book/price_levels.h"
#include "itch/itch_parser.h"

namespace book {

// The fast order book (production design).
//
//   orders:  OrderPool  (preallocated slots, free list)
//   lookup:  OrderMap   (order ref -> slot, flat open-addressing table)
//   levels:  PriceLevels per stock and side (sorted vector, best at back)
//   books:   one per Stock Locate, in a vector indexed by locate
//
// Everything is sized in the constructor. After start-up the only possible
// allocation is a PriceLevels vector growing past its reserve, which is
// counted (levelGrowths()) so it can be checked.
//
// The handler methods are defined in this header so the compiler can inline
// them into itch::parseMessage.
class FastBook : public itch::NullHandler {
public:
    // Real data peaks at about 1.9 million live orders (12302019 file),
    // so the default leaves 2x headroom.
    static constexpr std::size_t DEFAULT_MAX_ORDERS = 4 * 1024 * 1024;
    static constexpr std::size_t LEVELS_RESERVED_PER_SIDE = 64;

    explicit FastBook(std::size_t max_orders = 1 << 16)
        : pool_(max_orders),
          map_(max_orders * 2),  // keep the map at most half full
          books_(MAX_STOCKS) {
        for (auto& stock : books_) {
            stock.bids.setSide(Side::Buy);
            stock.asks.setSide(Side::Sell);
        }
    }

    // ---------------------------------------------------------------------
    // ITCH handler methods
    // ---------------------------------------------------------------------

    // Stock directory messages arrive before trading starts, so this is a
    // good moment to reserve level memory for that stock.
    void onStockDirectory(const itch::StockDirectory& m) {
        books_[m.locate].bids.reserve(LEVELS_RESERVED_PER_SIDE);
        books_[m.locate].asks.reserve(LEVELS_RESERVED_PER_SIDE);
    }

    void onAdd(const itch::AddOrder& m) {
        stats_.adds++;
        Side side = (m.side == itch::SIDE_BUY) ? Side::Buy : Side::Sell;
        addOrder(m.order_ref, m.locate, side, m.price, m.shares);
    }

    void onExecute(const itch::OrderExecuted& m) {
        // For 'C' the trade price may differ; shares leave the order's own level.
        stats_.executes++;
        reduceOrder(m.order_ref, m.shares);
    }

    void onCancel(const itch::OrderCancel& m) {
        stats_.cancels++;
        reduceOrder(m.order_ref, m.shares);
    }

    void onDelete(const itch::OrderDelete& m) {
        stats_.deletes++;

        uint32_t slot = map_.find(m.order_ref);
        if (slot == OrderMap::NOT_FOUND) {
            stats_.unknown_order++;
            return;
        }

        removeOrder(m.order_ref, slot);
    }

    void onReplace(const itch::OrderReplace& m) {
        stats_.replaces++;

        uint32_t slot = map_.find(m.old_order_ref);
        if (slot == OrderMap::NOT_FOUND) {
            stats_.unknown_order++;
            return;
        }

        // New order: new ref, new price, new shares, SAME stock and side.
        uint16_t locate = pool_[slot].locate;
        Side side = pool_[slot].side;

        removeOrder(m.old_order_ref, slot);
        addOrder(m.new_order_ref, locate, side, m.price, m.shares);
    }

    // ---------------------------------------------------------------------
    // Queries (same as ReferenceBook, so the two can be compared)
    // ---------------------------------------------------------------------

    Level bestBid(uint16_t locate) const { return books_[locate].bids.best(); }
    Level bestAsk(uint16_t locate) const { return books_[locate].asks.best(); }

    void topLevels(uint16_t locate, Side side, std::size_t depth, std::vector<Level>& out) const {
        levels(locate, side).top(depth, out);
    }

    std::size_t levelCount(uint16_t locate, Side side) const {
        return levels(locate, side).size();
    }

    std::size_t liveOrders() const { return pool_.inUse(); }
    const BookStats& stats() const { return stats_; }
    uint64_t poolFull() const { return pool_full_; }

    // Total number of times any level vector grew past its reserve.
    uint64_t levelGrowths() const {
        uint64_t total = 0;
        for (const auto& stock : books_) {
            total += stock.bids.growCount() + stock.asks.growCount();
        }
        return total;
    }

    void clear() {
        pool_.clear();
        map_.clear();
        for (auto& stock : books_) {
            stock.bids.clear();
            stock.asks.clear();
        }
        stats_ = BookStats{};
        pool_full_ = 0;
    }

private:
    struct StockBook {
        PriceLevels bids;
        PriceLevels asks;
    };

    PriceLevels& levels(uint16_t locate, Side side) {
        return side == Side::Buy ? books_[locate].bids : books_[locate].asks;
    }

    const PriceLevels& levels(uint16_t locate, Side side) const {
        return side == Side::Buy ? books_[locate].bids : books_[locate].asks;
    }

    void addOrder(uint64_t ref, uint16_t locate, Side side, uint32_t price, uint32_t shares) {
        uint32_t slot = pool_.allocate();
        if (slot == OrderPool::INVALID) {
            pool_full_++;
            return;
        }

        if (!map_.insert(ref, slot)) {
            // Already live (or ref 0 / map full): give the slot back.
            pool_.release(slot);
            stats_.duplicate_add++;
            return;
        }

        pool_[slot] = Order{shares, price, locate, side};
        levels(locate, side).add(price, shares);
    }

    void reduceOrder(uint64_t ref, uint32_t shares) {
        uint32_t slot = map_.find(ref);
        if (slot == OrderMap::NOT_FOUND) {
            stats_.unknown_order++;
            return;
        }

        Order& order = pool_[slot];

        if (shares > order.shares) {
            stats_.overfill++;
            shares = order.shares;
        }

        levels(order.locate, order.side).remove(order.price, shares);
        order.shares -= shares;

        if (order.shares == 0) {
            map_.erase(ref);
            pool_.release(slot);
        }
    }

    void removeOrder(uint64_t ref, uint32_t slot) {
        const Order& order = pool_[slot];
        levels(order.locate, order.side).remove(order.price, order.shares);
        map_.erase(ref);
        pool_.release(slot);
    }

    OrderPool pool_;
    OrderMap map_;
    std::vector<StockBook> books_;
    BookStats stats_;
    uint64_t pool_full_ = 0;
};

}  // namespace book
