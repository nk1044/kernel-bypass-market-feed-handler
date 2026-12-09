// timer_bench: how much does it cost to read the time, and how fine is it?
//
// We need to know this before trusting any latency number: if reading the
// counter costs 20 ns, a measured "30 ns" parse is mostly timer overhead.

#include <cstdint>
#include <iostream>

#include "common/arch/cpu.h"
#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/latency_recorder.h"

using namespace std;

int main() {
    const int iterations = 10'000'000;

    printRunInfo(cout);
    cout << '\n';

    // 1. Average cost of one readCounter() call.
    uint64_t start = monotonicNs();
    uint64_t sink = 0;
    for (int i = 0; i < iterations; ++i) {
        sink += readCounter();
    }
    uint64_t counter_cost_ns = monotonicNs() - start;

    // 2. Average cost of one monotonicNs() call (clock_gettime).
    start = monotonicNs();
    for (int i = 0; i < iterations; ++i) {
        sink += monotonicNs();
    }
    uint64_t clock_cost_ns = monotonicNs() - start;

    // 3. Resolution: the smallest non-zero step between two counter reads.
    uint64_t smallest_step = UINT64_MAX;
    for (int i = 0; i < iterations; ++i) {
        uint64_t a = readCounter();
        uint64_t b = readCounter();
        if (b > a && b - a < smallest_step) {
            smallest_step = b - a;
        }
    }

    // 4. Distribution of back-to-back read cost, in ticks.
    LatencyRecorder recorder(1'000'000);
    for (int i = 0; i < 1'000'000; ++i) {
        uint64_t a = readCounter();
        uint64_t b = readCounter();
        recorder.record(b - a);
    }

    double ns_per_tick = 1e9 / counterTicksPerSecond();

    cout << "readCounter():  " << static_cast<double>(counter_cost_ns) / iterations << " ns per call\n";
    cout << "monotonicNs():  " << static_cast<double>(clock_cost_ns) / iterations << " ns per call\n";
    cout << "1 counter tick: " << ns_per_tick << " ns\n";
    cout << "smallest step:  " << smallest_step << " ticks = "
         << static_cast<double>(smallest_step) * ns_per_tick << " ns\n";

    LatencyRecorder::printSummary(cout, "back-to-back", recorder.summarize(), ticksToNs);

    // Print sink so the compiler cannot delete the loops above.
    cout << "(ignore: " << (sink & 1) << ")\n";
    return 0;
}
