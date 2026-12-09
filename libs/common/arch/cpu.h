#pragma once

// The ONLY file with CPU-specific code. Everything else calls these functions,
// so the project builds on both arm64 (dev VM, Mac) and x86_64 (bench machine).

#include <chrono>
#include <cstddef>
#include <cstdint>

/*

Why not just use std::chrono::steady_clock everywhere?
    steady_clock calls clock_gettime(), which costs ~20-50 ns.
    Reading the CPU counter directly costs a few ns, so it disturbs
    the thing we are measuring much less.

    x86_64: rdtsc reads the Time Stamp Counter (ticks at a fixed rate on modern CPUs).
    arm64:  mrs cntvct_el0 reads the generic timer counter (often 24 MHz in VMs).

    The fence (lfence / isb) stops the CPU from running the read early,
    out of order with the code we are timing.

*/

inline uint64_t readCounter() {
#if defined(__x86_64__)
    uint32_t low = 0;
    uint32_t high = 0;
    asm volatile("lfence\n\trdtsc" : "=a"(low), "=d"(high) : : "memory");
    return (static_cast<uint64_t>(high) << 32) | low;
#elif defined(__aarch64__)
    uint64_t value = 0;
    asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value) : : "memory");
    return value;
#else
    // Unknown CPU: fall back to the OS clock (1 tick = 1 ns).
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count()
    );
#endif
}

// Ticks per second of readCounter(), if the CPU tells us directly.
// Returns 0 when it has to be measured instead (x86_64).
inline uint64_t counterFrequencyFromCpu() {
#if defined(__aarch64__)
    uint64_t frequency = 0;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    return frequency;
#elif defined(__x86_64__)
    return 0;
#else
    return 1'000'000'000;  // fallback clock is already in ns
#endif
}

// Hint to the CPU that we are in a spin-wait loop.
// It saves power and lets the other hyper-thread run.
inline void cpuRelax() {
#if defined(__x86_64__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#endif
}

// Size of one cache line. Used with alignas() to keep two hot variables
// on different lines (avoids false sharing).
// Apple M-series cores use 128-byte lines; most other CPUs use 64.
#if defined(__APPLE__) && defined(__aarch64__)
constexpr std::size_t CACHE_LINE_SIZE = 128;
#else
constexpr std::size_t CACHE_LINE_SIZE = 64;
#endif
