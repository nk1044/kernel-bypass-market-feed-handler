#pragma once

#include <cstdint>

enum class PaceMode {
    Max,       // send as fast as possible
    Realtime,  // keep the original gaps between messages
    Scaled,    // original gaps divided by `speed`
    Window     // fast-forward to window_start, then paced by `speed`, stop at window_end
};

struct PacerConfig {
    PaceMode mode = PaceMode::Max;
    double speed = 1.0;
    uint64_t window_start = 0;           // ITCH time (ns since midnight)
    uint64_t window_end = UINT64_MAX;
    uint64_t spin_threshold_ns = 200'000; // sleep until this close, then spin
};

// Decides WHEN each packet is sent.
//
// The schedule (targetTime) is a pure calculation, so it can be unit tested
// with made-up clock values. The waiting (waitUntil) is separate.
//
// Every target is computed from the START time, never by adding gaps to the
// previous send time; otherwise small errors would add up (drift).
class Pacer {
public:
    explicit Pacer(const PacerConfig& config) : config_(config) {}

    // Call once, with the current time and the first packet's ITCH timestamp.
    void start(uint64_t now_ns, uint64_t first_itch_timestamp);

    // When to send a packet whose first message has `itch_timestamp`.
    // `now_ns` is only used by window mode, to note when the window began.
    // Returns 0 for "send immediately".
    uint64_t targetTime(uint64_t itch_timestamp, uint64_t now_ns);

    // Window mode: true once messages are past the window end.
    bool pastWindowEnd(uint64_t itch_timestamp) const {
        return config_.mode == PaceMode::Window && itch_timestamp > config_.window_end;
    }

    bool isTimed() const { return config_.mode != PaceMode::Max; }

    // Sleeps, then spins, until monotonicNs() >= target_ns.
    // Returns how late we were (0 if on time). Counts late packets.
    uint64_t waitUntil(uint64_t target_ns);

    uint64_t latePackets() const { return late_packets_; }
    uint64_t maxLatenessNs() const { return max_lateness_ns_; }

private:
    PacerConfig config_;
    uint64_t start_ns_ = 0;
    uint64_t itch_start_ = 0;
    bool window_started_ = false;
    uint64_t late_packets_ = 0;
    uint64_t max_lateness_ns_ = 0;
};
