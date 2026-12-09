#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "book/book_types.h"

namespace book {

// The price levels of ONE side of ONE stock's book.
//
// Stored as a sorted vector with the BEST level at the BACK:
//   bids: ascending prices  -> back() is the highest bid
//   asks: descending prices -> back() is the lowest ask
//
// Why this layout?
//   - Most changes happen at or near the best price, i.e. near the back,
//     so inserting or erasing there moves very few elements.
//   - The levels sit next to each other in memory (no pointer chasing).
//   - best() is just back().
// Real prices range from $0.0001 to $199,999.99, so an array indexed by
// price tick would be far too big; a sorted vector adapts to any range.
class PriceLevels {
public:
    explicit PriceLevels(Side side = Side::Buy) : side_(side) {}

    void setSide(Side side) { side_ = side; }

    // Reserve room up front, so normal days never allocate on the hot path.
    void reserve(std::size_t count) { levels_.reserve(count); }

    // Adds shares at a price, creating the level if needed.
    void add(uint32_t price, uint64_t shares) {
        std::size_t i = findIndex(price);

        if (i < levels_.size() && levels_[i].price == price) {
            levels_[i].shares += shares;
            return;
        }

        if (levels_.size() == levels_.capacity()) {
            ++grow_count_;  // the vector is about to reallocate
        }
        levels_.insert(levels_.begin() + static_cast<std::ptrdiff_t>(i), Level{price, shares});
    }

    // Removes shares from a price level; the level is erased when it hits zero.
    // Returns false if the level does not exist.
    bool remove(uint32_t price, uint64_t shares) {
        std::size_t i = findIndex(price);

        if (i >= levels_.size() || levels_[i].price != price) {
            return false;
        }

        if (shares >= levels_[i].shares) {
            levels_.erase(levels_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            levels_[i].shares -= shares;
        }

        return true;
    }

    // Best level, or an empty Level{} if this side has no orders.
    Level best() const {
        return levels_.empty() ? Level{} : levels_.back();
    }

    // Best `depth` levels, best first.
    void top(std::size_t depth, std::vector<Level>& out) const {
        out.clear();
        for (std::size_t n = 0; n < depth && n < levels_.size(); ++n) {
            out.push_back(levels_[levels_.size() - 1 - n]);
        }
    }

    std::size_t size() const { return levels_.size(); }
    bool empty() const { return levels_.empty(); }
    uint64_t growCount() const { return grow_count_; }

    void clear() { levels_.clear(); }

private:
    // true if price `a` belongs closer to the back (better) than price `b`
    bool isBetter(uint32_t a, uint32_t b) const {
        return side_ == Side::Buy ? a > b : a < b;
    }

    // Index of the level with this price, or where it should be inserted.
    std::size_t findIndex(uint32_t price) const {
        std::size_t n = levels_.size();

        // Fast path: most updates hit the best level.
        if (n > 0 && levels_[n - 1].price == price) {
            return n - 1;
        }

        // Binary search for the first level that is NOT worse than `price`.
        std::size_t low = 0;
        std::size_t high = n;
        while (low < high) {
            std::size_t mid = low + (high - low) / 2;
            if (isBetter(price, levels_[mid].price)) {
                low = mid + 1;
            } else {
                high = mid;
            }
        }
        return low;
    }

    std::vector<Level> levels_;
    Side side_;
    uint64_t grow_count_ = 0;
};

}  // namespace book
