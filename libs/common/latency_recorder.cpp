#include "common/latency_recorder.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <ostream>

LatencyRecorder::LatencyRecorder(std::size_t capacity, uint32_t sample_every)
    : samples_(capacity, 0),
      sample_every_(sample_every == 0 ? 1 : sample_every) {
    // vector(capacity, 0) writes every element once, so the pages are
    // already touched and the first record() calls do not page-fault.
}

void LatencyRecorder::clear() {
    count_ = 0;
    overflow_ = 0;
    seen_ = 0;
}

uint64_t percentile(const std::vector<uint64_t>& sorted, std::size_t count, double percent) {
    if (count == 0) {
        return 0;
    }

    // Nearest rank: the smallest value that at least `percent`% of samples are <= to.
    double rank = std::ceil(percent / 100.0 * static_cast<double>(count));
    std::size_t index = rank < 1.0 ? 0 : static_cast<std::size_t>(rank) - 1;

    if (index >= count) {
        index = count - 1;
    }

    return sorted[index];
}

LatencyRecorder::Summary LatencyRecorder::summarize() {
    Summary s;
    s.count = count_;

    if (count_ == 0) {
        return s;
    }

    auto end = samples_.begin() + static_cast<std::ptrdiff_t>(count_);
    std::sort(samples_.begin(), end);

    double total = 0.0;
    for (std::size_t i = 0; i < count_; ++i) {
        total += static_cast<double>(samples_[i]);
    }

    s.min = samples_[0];
    s.max = samples_[count_ - 1];
    s.mean = total / static_cast<double>(count_);
    s.p50 = percentile(samples_, count_, 50.0);
    s.p90 = percentile(samples_, count_, 90.0);
    s.p99 = percentile(samples_, count_, 99.0);
    s.p999 = percentile(samples_, count_, 99.9);
    s.p9999 = percentile(samples_, count_, 99.99);

    return s;
}

bool LatencyRecorder::writeCsv(const std::string& path, uint64_t (*ticks_to_ns)(uint64_t)) const {
    std::ofstream file(path);
    if (!file) {
        return false;
    }

    file << (ticks_to_ns ? "ns\n" : "value\n");
    for (std::size_t i = 0; i < count_; ++i) {
        file << (ticks_to_ns ? ticks_to_ns(samples_[i]) : samples_[i]) << '\n';
    }

    return static_cast<bool>(file);
}

void LatencyRecorder::printSummary(
    std::ostream& out,
    const std::string& label,
    const Summary& s,
    uint64_t (*ticks_to_ns)(uint64_t)
) {
    auto ns = [&](uint64_t value) {
        return ticks_to_ns ? ticks_to_ns(value) : value;
    };

    double mean_ns = ticks_to_ns
        ? static_cast<double>(ticks_to_ns(static_cast<uint64_t>(s.mean)))
        : s.mean;

    out << std::left << std::setw(14) << label << std::right
        << " n=" << s.count
        << " min=" << ns(s.min)
        << " p50=" << ns(s.p50)
        << " p90=" << ns(s.p90)
        << " p99=" << ns(s.p99)
        << " p99.9=" << ns(s.p999)
        << " p99.99=" << ns(s.p9999)
        << " max=" << ns(s.max)
        << std::fixed << std::setprecision(1)
        << " mean=" << mean_ns
        << " (ns)\n";
}
