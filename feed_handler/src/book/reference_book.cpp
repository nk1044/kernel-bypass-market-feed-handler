#include "book/reference_book.h"

namespace book {

namespace {

Side toSide(char side) {
    return side == itch::SIDE_BUY ? Side::Buy : Side::Sell;
}

// Copies the first `depth` entries of a level map into `out`.
template <typename LevelMap>
void copyTop(const LevelMap& levels, std::size_t depth, std::vector<Level>& out) {
    for (const auto& [price, shares] : levels) {
        if (out.size() == depth) {
            break;
        }
        out.push_back(Level{price, shares});
    }
}

}  // namespace

ReferenceBook::ReferenceBook() : books_(MAX_STOCKS) {}

// ---------------------------------------------------------------------------
// ITCH handlers
// ---------------------------------------------------------------------------

void ReferenceBook::onAdd(const itch::AddOrder& m) {
    stats_.adds++;
    addOrder(m.order_ref, m.locate, toSide(m.side), m.price, m.shares);
}

void ReferenceBook::onExecute(const itch::OrderExecuted& m) {
    // For 'C' messages the trade price can differ, but the shares come off
    // the order's own (stored) price level.
    stats_.executes++;
    reduceOrder(m.order_ref, m.shares);
}

void ReferenceBook::onCancel(const itch::OrderCancel& m) {
    stats_.cancels++;
    reduceOrder(m.order_ref, m.shares);
}

void ReferenceBook::onDelete(const itch::OrderDelete& m) {
    stats_.deletes++;
    removeOrder(m.order_ref);
}

void ReferenceBook::onReplace(const itch::OrderReplace& m) {
    stats_.replaces++;

    auto it = orders_.find(m.old_order_ref);
    if (it == orders_.end()) {
        stats_.unknown_order++;
        return;
    }

    // The new order keeps the old one's stock and side.
    uint16_t locate = it->second.locate;
    Side side = it->second.side;

    removeOrder(m.old_order_ref);
    addOrder(m.new_order_ref, locate, side, m.price, m.shares);
}

// ---------------------------------------------------------------------------
// Order changes
// ---------------------------------------------------------------------------

void ReferenceBook::addOrder(uint64_t ref, uint16_t locate, Side side, uint32_t price, uint32_t shares) {
    if (orders_.count(ref) != 0) {
        stats_.duplicate_add++;
        return;
    }

    Order order{locate, side, price, shares};
    orders_[ref] = order;
    changeLevel(order, shares);
}

void ReferenceBook::reduceOrder(uint64_t ref, uint32_t shares) {
    auto it = orders_.find(ref);
    if (it == orders_.end()) {
        stats_.unknown_order++;
        return;
    }

    Order& order = it->second;

    if (shares > order.shares) {
        stats_.overfill++;
        shares = order.shares;
    }

    changeLevel(order, -static_cast<int64_t>(shares));
    order.shares -= shares;

    if (order.shares == 0) {
        orders_.erase(it);
    }
}

void ReferenceBook::removeOrder(uint64_t ref) {
    auto it = orders_.find(ref);
    if (it == orders_.end()) {
        stats_.unknown_order++;
        return;
    }

    changeLevel(it->second, -static_cast<int64_t>(it->second.shares));
    orders_.erase(it);
}

// Adds `delta` shares (can be negative) to the order's price level,
// and deletes the level when it reaches zero.
void ReferenceBook::changeLevel(const Order& order, int64_t delta) {
    StockBook& stock = books_[order.locate];

    if (order.side == Side::Buy) {
        auto& shares = stock.bids[order.price];
        shares = static_cast<uint64_t>(static_cast<int64_t>(shares) + delta);
        if (shares == 0) {
            stock.bids.erase(order.price);
        }
    } else {
        auto& shares = stock.asks[order.price];
        shares = static_cast<uint64_t>(static_cast<int64_t>(shares) + delta);
        if (shares == 0) {
            stock.asks.erase(order.price);
        }
    }
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

Level ReferenceBook::bestBid(uint16_t locate) const {
    const auto& bids = books_[locate].bids;
    if (bids.empty()) {
        return Level{};
    }
    return Level{bids.begin()->first, bids.begin()->second};
}

Level ReferenceBook::bestAsk(uint16_t locate) const {
    const auto& asks = books_[locate].asks;
    if (asks.empty()) {
        return Level{};
    }
    return Level{asks.begin()->first, asks.begin()->second};
}

void ReferenceBook::topLevels(uint16_t locate, Side side, std::size_t depth, std::vector<Level>& out) const {
    out.clear();
    if (side == Side::Buy) {
        copyTop(books_[locate].bids, depth, out);
    } else {
        copyTop(books_[locate].asks, depth, out);
    }
}

std::size_t ReferenceBook::levelCount(uint16_t locate, Side side) const {
    return side == Side::Buy ? books_[locate].bids.size() : books_[locate].asks.size();
}

void ReferenceBook::clear() {
    orders_.clear();
    for (auto& stock : books_) {
        stock.bids.clear();
        stock.asks.clear();
    }
    stats_ = BookStats{};
}

}  // namespace book
