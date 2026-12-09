#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "common/arch/cpu.h"

// Single-producer / single-consumer lock-free ring buffer.
//
// Exactly ONE thread calls tryPush() and exactly ONE other thread calls
// tryPop(). No locks, no allocation after construction.
//
// How it works:
//   tail_ = how many items the producer has written (only the producer writes it)
//   head_ = how many items the consumer has read     (only the consumer writes it)
//   used  = tail_ - head_;  full when used == capacity, empty when 0
//   slot for item number i = i & (capacity - 1)   (capacity is a power of two)
//
// Memory ordering:
//   producer: write the slot, THEN tail_.store(release)
//   consumer: tail_.load(acquire), THEN read the slot
// "release" makes the slot write visible before the new tail_; "acquire"
// makes sure we read the slot only after seeing that tail_. Same in the other
// direction for head_ (so the producer never overwrites a slot still being read).
//
// Performance details:
//   - head_ and tail_ sit on different cache lines (alignas), so the two
//     cores don't fight over one line ("false sharing").
//   - each side keeps a CACHED copy of the other side's index and only reads
//     the real atomic when the ring looks full / empty. That cuts the
//     cross-core traffic to almost nothing while the ring is busy.
template <typename T>
class SpscRing {
public:
    explicit SpscRing(std::size_t capacity)
        : slots_(capacity), mask_(capacity - 1) {
        if (capacity < 2 || (capacity & (capacity - 1)) != 0) {
            throw std::invalid_argument("SpscRing capacity must be a power of two >= 2");
        }
    }

    // Producer thread only. Returns false if the ring is full.
    bool tryPush(const T& item) {
        const uint64_t tail = tail_.load(std::memory_order_relaxed);

        if (tail - cached_head_ == slots_.size()) {
            cached_head_ = head_.load(std::memory_order_acquire);
            if (tail - cached_head_ == slots_.size()) {
                return false;
            }
        }

        slots_[tail & mask_] = item;
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // Consumer thread only. Returns false if the ring is empty.
    bool tryPop(T& item) {
        const uint64_t head = head_.load(std::memory_order_relaxed);

        if (head == cached_tail_) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (head == cached_tail_) {
                return false;
            }
        }

        item = slots_[head & mask_];
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    // Producer: spin until there is room (counts how often the ring was full).
    void push(const T& item) {
        while (!tryPush(item)) {
            full_spins_++;
            cpuRelax();
        }
    }

    std::size_t capacity() const { return slots_.size(); }

    // Approximate (the other thread may be changing it).
    std::size_t size() const {
        return static_cast<std::size_t>(tail_.load(std::memory_order_acquire) -
                                        head_.load(std::memory_order_acquire));
    }

    uint64_t fullSpins() const { return full_spins_; }

private:
    // Consumer-owned line
    alignas(CACHE_LINE_SIZE) std::atomic<uint64_t> head_{0};
    uint64_t cached_tail_ = 0;

    // Producer-owned line
    alignas(CACHE_LINE_SIZE) std::atomic<uint64_t> tail_{0};
    uint64_t cached_head_ = 0;
    uint64_t full_spins_ = 0;

    // Shared, read-only after construction
    alignas(CACHE_LINE_SIZE) std::vector<T> slots_;
    std::size_t mask_;
};
