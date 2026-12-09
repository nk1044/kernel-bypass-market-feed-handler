// spsc_pingpong: what does it cost to hand data from one core to another?
//
// Two threads, two SPSC rings (A -> B and B -> A). Thread A sends a number,
// thread B sends it straight back. Half the round trip is the one-way handoff
// cost that the two-thread pipeline (Model B) pays per message.
//
// Also measures one-way throughput: how many items/s one producer can push
// through one ring to one consumer.
//
// Usage: ./spsc_pingpong [core_a core_b]   (pinning works on Linux only)

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#include "common/arch/cpu.h"
#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/latency_recorder.h"
#include "common/spsc_ring.h"

using namespace std;

int main(int argc, char* argv[]) {
    int core_a = argc > 2 ? stoi(argv[1]) : -1;
    int core_b = argc > 2 ? stoi(argv[2]) : -1;

    printRunInfo(cout);
    cout << '\n';

    // ---- 1. round trip latency ----
    const int round_trips = 1'000'000;
    SpscRing<uint64_t> to_b(1024);
    SpscRing<uint64_t> to_a(1024);
    LatencyRecorder recorder(round_trips);

    thread echo([&] {
        pinThreadToCore(core_b);
        uint64_t value = 0;
        for (int i = 0; i < round_trips; ++i) {
            while (!to_b.tryPop(value)) {
                cpuRelax();
            }
            to_a.push(value);
        }
    });

    pinThreadToCore(core_a);
    counterTicksPerSecond();

    for (int i = 0; i < round_trips; ++i) {
        uint64_t start = readCounter();
        to_b.push(start);

        uint64_t value = 0;
        while (!to_a.tryPop(value)) {
            cpuRelax();
        }
        recorder.record(readCounter() - start);
    }
    echo.join();

    LatencyRecorder::printSummary(cout, "round trip", recorder.summarize(), ticksToNs);

    // ---- 2. one-way throughput ----
    const uint64_t items = 100'000'000;
    SpscRing<uint64_t> ring(4096);
    atomic<uint64_t> checksum{0};

    thread consumer([&] {
        pinThreadToCore(core_b);
        uint64_t value = 0;
        uint64_t sum = 0;
        for (uint64_t i = 0; i < items; ++i) {
            while (!ring.tryPop(value)) {
                cpuRelax();
            }
            sum += value;
        }
        checksum = sum;
    });

    uint64_t start_ns = monotonicNs();
    for (uint64_t i = 0; i < items; ++i) {
        ring.push(i);
    }
    consumer.join();
    double seconds = static_cast<double>(monotonicNs() - start_ns) / 1e9;

    cout << "throughput     " << static_cast<double>(items) / seconds / 1e6 << " M items/s"
         << "  (producer found the ring full " << ring.fullSpins() << " times)\n";
    cout << "checksum ok:   " << (checksum == items * (items - 1) / 2 ? "yes" : "NO") << '\n';
    return 0;
}
