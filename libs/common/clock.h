#pragma once

#include <cstdint>

#include "common/arch/cpu.h"

// OS clocks, in nanoseconds. Each call is a (fast, vDSO) system call.
uint64_t monotonicNs();   // never jumps; use for intervals
uint64_t realtimeNs();    // wall-clock time since 1970; use to compare with kernel timestamps

// Ticks per second of readCounter(). Measured once, on the first call
// (takes ~100 ms on x86_64), then cached. Call it once at start-up,
// never on the hot path.
double counterTicksPerSecond();

// Converts a number of counter ticks to nanoseconds.
// Do this AFTER a run, not while measuring.
uint64_t ticksToNs(uint64_t ticks);
