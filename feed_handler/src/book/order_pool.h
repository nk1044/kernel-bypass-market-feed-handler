#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "book/book_types.h"

namespace book {

// One live order, as the fast book stores it. 12 bytes, so 5 fit in a
// 64-byte cache line. Orders are referred to by a 32-bit slot index instead
// of a 64-bit pointer.
struct Order {
    uint32_t shares;
    uint32_t price;
    uint16_t locate;
    Side side;
};

static_assert(sizeof(Order) == 12);

// A fixed-size pool of Order slots.
//
// All memory is allocated in the constructor. allocate() and release() are
// O(1) and never touch the heap: freed slot indices go on a stack and are
// handed out again first.
class OrderPool {
public:
    static constexpr uint32_t INVALID = UINT32_MAX;

    explicit OrderPool(std::size_t capacity)
        : slots_(capacity) {
        free_.reserve(capacity);  // so release() never allocates
    }

    // Returns a free slot index, or INVALID if the pool is full.
    uint32_t allocate() {
        if (!free_.empty()) {
            uint32_t index = free_.back();
            free_.pop_back();
            ++in_use_;
            return index;
        }

        if (next_unused_ < slots_.size()) {
            ++in_use_;
            return static_cast<uint32_t>(next_unused_++);
        }

        return INVALID;
    }

    void release(uint32_t index) {
        free_.push_back(index);
        --in_use_;
    }

    Order& operator[](uint32_t index) { return slots_[index]; }
    const Order& operator[](uint32_t index) const { return slots_[index]; }

    std::size_t inUse() const { return in_use_; }
    std::size_t capacity() const { return slots_.size(); }

    // Forget every order (keeps the memory).
    void clear() {
        free_.clear();
        next_unused_ = 0;
        in_use_ = 0;
    }

private:
    std::vector<Order> slots_;
    std::vector<uint32_t> free_;  // stack of released slots
    std::size_t next_unused_ = 0; // slots never handed out yet start here
    std::size_t in_use_ = 0;
};

}  // namespace book
