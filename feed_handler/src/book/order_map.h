#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace book {

// Hash map from order reference number (uint64) to pool slot index (uint32).
//
// Why not std::unordered_map?
//   unordered_map allocates one heap node per entry and follows pointers,
//   so almost every lookup is a cache miss. This map is ONE flat array:
//   a lookup usually touches one or two cache lines and never allocates.
//
// Design ("open addressing" with "linear probing"):
//   - capacity is a power of two, so `hash & mask` replaces a slow `%`
//   - each key has a home slot; if it's taken, try the next slot, and so on
//   - key 0 marks an empty slot (ITCH reference numbers start at 1)
//   - erase uses "backward shift": later entries of the same probe chain are
//     moved back, so no "deleted" markers are needed and chains stay short
class OrderMap {
public:
    static constexpr uint32_t NOT_FOUND = UINT32_MAX;

    // Room for at least `min_capacity` slots. Keep the map at most ~half full
    // for short probe chains.
    explicit OrderMap(std::size_t min_capacity) {
        std::size_t capacity = 16;
        while (capacity < min_capacity) {
            capacity *= 2;
        }

        entries_.resize(capacity);
        mask_ = capacity - 1;

        // log2(capacity), for the hash below
        while ((std::size_t{1} << bits_) < capacity) {
            ++bits_;
        }
    }

    // Returns false if the key is 0, already present, or the map is full.
    bool insert(uint64_t key, uint32_t value) {
        if (key == EMPTY || size_ + 1 >= entries_.size()) {
            return false;
        }

        std::size_t i = home(key);
        while (entries_[i].key != EMPTY) {
            if (entries_[i].key == key) {
                return false;
            }
            i = (i + 1) & mask_;
        }

        entries_[i].key = key;
        entries_[i].value = value;
        ++size_;
        return true;
    }

    uint32_t find(uint64_t key) const {
        if (key == EMPTY) {
            return NOT_FOUND;
        }

        std::size_t i = home(key);
        while (entries_[i].key != EMPTY) {
            if (entries_[i].key == key) {
                return entries_[i].value;
            }
            i = (i + 1) & mask_;
        }

        return NOT_FOUND;
    }

    bool erase(uint64_t key) {
        if (key == EMPTY) {
            return false;
        }

        // 1. Find the key.
        std::size_t hole = home(key);
        while (entries_[hole].key != key) {
            if (entries_[hole].key == EMPTY) {
                return false;
            }
            hole = (hole + 1) & mask_;
        }

        // 2. Backward shift: walk the rest of the chain. Any entry that is
        //    allowed to sit in the hole (its home is at or before the hole)
        //    moves into it, and its old slot becomes the new hole.
        std::size_t next = (hole + 1) & mask_;
        while (entries_[next].key != EMPTY) {
            std::size_t next_home = home(entries_[next].key);

            // Distance (going forward, with wrap-around) from home to each slot.
            std::size_t dist_to_hole = (hole - next_home) & mask_;
            std::size_t dist_to_next = (next - next_home) & mask_;

            if (dist_to_hole < dist_to_next) {
                entries_[hole] = entries_[next];
                hole = next;
            }

            next = (next + 1) & mask_;
        }

        entries_[hole].key = EMPTY;
        --size_;
        return true;
    }

    void clear() {
        for (auto& entry : entries_) {
            entry.key = EMPTY;
        }
        size_ = 0;
    }

    std::size_t size() const { return size_; }
    std::size_t capacity() const { return entries_.size(); }

private:
    static constexpr uint64_t EMPTY = 0;

    struct Entry {
        uint64_t key = EMPTY;
        uint32_t value = 0;
    };

    // Fibonacci hashing: multiply by 2^64 / golden ratio and keep the top bits.
    // Reference numbers are mostly consecutive; this spreads them out evenly.
    std::size_t home(uint64_t key) const {
        return static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ULL) >> (64 - bits_));
    }

    std::vector<Entry> entries_;
    std::size_t mask_ = 0;
    std::size_t size_ = 0;
    unsigned bits_ = 0;
};

}  // namespace book
