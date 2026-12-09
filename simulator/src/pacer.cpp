#include "pacer.h"

#include <chrono>
#include <thread>

#include "common/arch/cpu.h"
#include "common/clock.h"

// A packet counts as "late" if it goes out more than this after its target.
constexpr uint64_t LATE_THRESHOLD_NS = 10'000;

void Pacer::start(uint64_t now_ns, uint64_t first_itch_timestamp) {
    start_ns_ = now_ns;
    itch_start_ = first_itch_timestamp;
    window_started_ = false;
}

uint64_t Pacer::targetTime(uint64_t itch_timestamp, uint64_t now_ns) {
    double speed = config_.speed > 0 ? config_.speed : 1.0;

    switch (config_.mode) {
        case PaceMode::Max:
            return 0;

        case PaceMode::Realtime:
            speed = 1.0;
            [[fallthrough]];

        case PaceMode::Scaled: {
            uint64_t itch_elapsed = itch_timestamp > itch_start_ ? itch_timestamp - itch_start_ : 0;
            return start_ns_ + static_cast<uint64_t>(static_cast<double>(itch_elapsed) / speed);
        }

        case PaceMode::Window: {
            // Before the window: fast-forward (send at once). We must not SKIP
            // these messages, or the receiver's book would miss orders.
            if (itch_timestamp < config_.window_start) {
                return 0;
            }

            // First packet inside the window: the paced clock starts now.
            if (!window_started_) {
                window_started_ = true;
                start_ns_ = now_ns;
                itch_start_ = itch_timestamp;
            }

            uint64_t itch_elapsed = itch_timestamp - itch_start_;
            return start_ns_ + static_cast<uint64_t>(static_cast<double>(itch_elapsed) / speed);
        }
    }
    return 0;
}

uint64_t Pacer::waitUntil(uint64_t target_ns) {
    uint64_t now = monotonicNs();

    // Far away: sleep most of the gap, to save CPU.
    if (target_ns > now + config_.spin_threshold_ns) {
        uint64_t sleep_ns = target_ns - now - config_.spin_threshold_ns;
        std::this_thread::sleep_for(std::chrono::nanoseconds(sleep_ns));
    }

    // Close: spin for precision.
    now = monotonicNs();
    while (now < target_ns) {
        cpuRelax();
        now = monotonicNs();
    }

    uint64_t lateness = now - target_ns;
    if (lateness > LATE_THRESHOLD_NS) {
        late_packets_++;
    }
    if (lateness > max_lateness_ns_) {
        max_lateness_ns_ = lateness;
    }
    return lateness;
}
