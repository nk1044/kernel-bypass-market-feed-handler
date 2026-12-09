#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "common/itch_file_reader.h"

// Finds any already-published message by sequence number, for retransmission.
//
// Rule of this project: the Nth message of the file has sequence number N.
// So the history only needs to remember WHERE in the file some messages are:
// it stores the file offset of every STRIDE-th message (a "checkpoint").
// To find message s: jump to the checkpoint just before it, then step forward
// at most STRIDE-1 messages using the length prefixes.
//
// Memory: one 8-byte offset per 64 messages (~35 MB for a full day),
// allocated up front, so it never reallocates while another thread reads it.
//
// Threads: the main (packing) thread writes, the retransmission thread reads.
//   writer: store checkpoints, then publish(highest) with RELEASE
//   reader: load highest with ACQUIRE, then read checkpoints <= highest
// The release/acquire pair guarantees the reader sees the checkpoints.
class History {
public:
    static constexpr uint64_t STRIDE = 64;

    explicit History(const ItchFileReader& reader);

    // Main thread: called for every message as it is packed.
    void recordMessage(uint64_t sequence, uint64_t file_offset) {
        if ((sequence - 1) % STRIDE == 0) {
            uint64_t index = (sequence - 1) / STRIDE;
            if (index < checkpoints_.size()) {
                checkpoints_[index] = file_offset;
            }
        }
    }

    // Main thread: every message up to and including `highest_sequence` may
    // now be retransmitted. Call after the packet is built, BEFORE faults are
    // applied (a dropped packet was still "sent" by the exchange).
    void publish(uint64_t highest_sequence) {
        highest_.store(highest_sequence, std::memory_order_release);
    }

    // Any thread: file offset of message `sequence`.
    // Returns false if it has not been published (or is 0).
    bool find(uint64_t sequence, uint64_t& file_offset) const;

    uint64_t highestSequence() const {
        return highest_.load(std::memory_order_acquire);
    }

private:
    const ItchFileReader& reader_;
    std::vector<uint64_t> checkpoints_;
    std::atomic<uint64_t> highest_{0};
};
