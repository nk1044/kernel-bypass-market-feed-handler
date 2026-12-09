#pragma once

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "book/fast_book.h"
#include "book/snapshot.h"
#include "common/arch/cpu.h"
#include "common/clock.h"
#include "common/latency_recorder.h"
#include "itch/itch_parser.h"
#include "pipeline/feed_config.h"

// (sequence, monotonic ns when the book finished applying it)
// Joined later with the simulator's send times by the wire_latency tool.
struct E2eSample {
    uint64_t sequence;
    uint64_t book_done_ns;
};

// The last stage of the pipeline: ITCH parser -> fast book, plus the
// measurements taken right after each book update.
//
// Used directly by the receive thread in the single-thread model, and by the
// book thread in the two-thread model. Everything is allocated in the
// constructor.
class BookStage {
public:
    explicit BookStage(const FeedConfig& config)
        : book_(book::FastBook::DEFAULT_MAX_ORDERS),
          latency_(config.max_samples, config.sample_every),
          warmup_(config.warmup),
          e2e_every_(config.e2e_every),
          snapshot_at_(config.snapshot_at),
          snapshot_file_(config.snapshot_file),
          depth_(config.depth) {
        e2e_.reserve(8'000'000);
    }

    // Applies one message. `rx_ticks` is when its packet reached user space.
    void apply(uint64_t sequence, const uint8_t* message, uint16_t length, uint64_t rx_ticks) {
        if (itch::parseMessage(message, length, book_) != itch::ParseStatus::Ok) {
            parse_errors_++;
        }
        messages_++;

        // Nothing is measured during the warm-up (e.g. the fast-forward
        // before a window-mode replay).
        if (sequence > warmup_) {
            // T4 - T2: user-space receive -> book updated
            latency_.record(readCounter() - rx_ticks);

            // T4 samples for wire_latency (T4 - T0)
            if (sequence % e2e_every_ == 0 && e2e_.size() < e2e_.capacity()) {
                e2e_.push_back({sequence, monotonicNs()});
            }
        }

        if (sequence == snapshot_at_) {
            writeSnapshot();
        }
    }

    void markStale() { stale_ = true; }

    bool stale() const { return stale_; }
    uint64_t messages() const { return messages_; }
    uint64_t parseErrors() const { return parse_errors_; }
    const book::FastBook& book() const { return book_; }
    LatencyRecorder& latency() { return latency_; }

    bool writeE2e(const std::string& path) const {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(e2e_.data()),
                  static_cast<std::streamsize>(e2e_.size() * sizeof(E2eSample)));
        return static_cast<bool>(out);
    }
    std::size_t e2eSamples() const { return e2e_.size(); }

private:
    void writeSnapshot() {
        std::ofstream out(snapshot_file_);
        book::writeSnapshot(book_, out, depth_);
        std::cout << "snapshot at sequence " << snapshot_at_ << " -> " << snapshot_file_
                  << (stale_ ? " (WARNING: book is stale)" : "") << '\n';
    }

    book::FastBook book_;
    LatencyRecorder latency_;
    std::vector<E2eSample> e2e_;

    uint64_t warmup_;
    uint32_t e2e_every_;
    uint64_t snapshot_at_;
    std::string snapshot_file_;
    std::size_t depth_;

    uint64_t messages_ = 0;
    uint64_t parse_errors_ = 0;
    bool stale_ = false;
};
