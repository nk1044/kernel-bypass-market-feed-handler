#include "common/clock.h"

#include <time.h>

namespace {

uint64_t readClock(clockid_t id) {
    timespec ts {};
    clock_gettime(id, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1'000'000'000ULL +
           static_cast<uint64_t>(ts.tv_nsec);
}

// Counts how many counter ticks happen during ~100 ms of OS time.
double measureCounterFrequency() {
    const uint64_t wait_ns = 100'000'000;

    uint64_t start_ns = monotonicNs();
    uint64_t start_ticks = readCounter();

    while (monotonicNs() - start_ns < wait_ns) {
        cpuRelax();
    }

    uint64_t end_ticks = readCounter();
    uint64_t end_ns = monotonicNs();

    double seconds = static_cast<double>(end_ns - start_ns) / 1e9;
    return static_cast<double>(end_ticks - start_ticks) / seconds;
}

}  // namespace

uint64_t monotonicNs() {
#if defined(CLOCK_MONOTONIC_RAW)
    return readClock(CLOCK_MONOTONIC_RAW);  // not adjusted by NTP
#else
    return readClock(CLOCK_MONOTONIC);
#endif
}

uint64_t realtimeNs() {
    return readClock(CLOCK_REALTIME);
}

double counterTicksPerSecond() {
    // A static local is initialised exactly once, even with many threads.
    static const double ticks_per_second = [] {
        uint64_t from_cpu = counterFrequencyFromCpu();
        if (from_cpu != 0) {
            return static_cast<double>(from_cpu);
        }
        return measureCounterFrequency();
    }();

    return ticks_per_second;
}

uint64_t ticksToNs(uint64_t ticks) {
    static const double ns_per_tick = 1e9 / counterTicksPerSecond();
    return static_cast<uint64_t>(static_cast<double>(ticks) * ns_per_tick);
}
