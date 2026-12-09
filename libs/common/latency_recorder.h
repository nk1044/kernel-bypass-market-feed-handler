#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

// Collects latency samples during a run and reports percentiles afterwards.
//
// Rules from the design doc:
//   - all memory is allocated up front, in the constructor
//   - record() is one store + one increment (no allocation, no printing)
//   - sorting and percentiles happen only after the run
//
// The recorder does not care about units. Usually we record raw counter
// ticks and convert to ns when printing (see ticksToNs in clock.h).
class LatencyRecorder {
public:
    struct Summary {
        std::size_t count = 0;
        uint64_t min = 0;
        uint64_t p50 = 0;
        uint64_t p90 = 0;
        uint64_t p99 = 0;
        uint64_t p999 = 0;
        uint64_t p9999 = 0;
        uint64_t max = 0;
        double mean = 0.0;
    };

    // capacity = most samples we will keep. Extra samples are counted, not stored.
    // sample_every = keep 1 of every N samples (1 = keep all). Caps memory on long runs.
    explicit LatencyRecorder(std::size_t capacity, uint32_t sample_every = 1);

    void record(uint64_t value) {
        if (++seen_ < sample_every_) {
            return;
        }
        seen_ = 0;

        if (count_ < samples_.size()) {
            samples_[count_] = value;
            ++count_;
        } else {
            ++overflow_;
        }
    }

    // Throws away all samples (keeps the memory). Use it after a warm-up.
    void clear();

    std::size_t count() const { return count_; }
    uint64_t overflow() const { return overflow_; }

    // Sorts the samples (so call it only after the run) and computes percentiles.
    Summary summarize();

    // Writes "value" per line, in the order the samples were recorded.
    // Call before summarize() if you want the original order.
    // ticks_to_ns converts each value first (nullptr = write as recorded).
    bool writeCsv(const std::string& path, uint64_t (*ticks_to_ns)(uint64_t) = nullptr) const;

    // One-line, human-readable summary. ticks_to_ns converts each value
    // before printing (pass nullptr if values are already in ns).
    static void printSummary(
        std::ostream& out,
        const std::string& label,
        const Summary& summary,
        uint64_t (*ticks_to_ns)(uint64_t) = nullptr
    );

private:
    std::vector<uint64_t> samples_;
    std::size_t count_ = 0;
    uint64_t overflow_ = 0;
    uint32_t sample_every_ = 1;
    uint32_t seen_ = 0;
};

// Percentile using the "nearest rank" method on a SORTED array.
// percent is 0-100, e.g. 99.9.
uint64_t percentile(const std::vector<uint64_t>& sorted, std::size_t count, double percent);
