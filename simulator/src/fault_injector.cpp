#include "fault_injector.h"

#include <fstream>

const char* faultName(FaultType type) {
    switch (type) {
        case FaultType::Drop:      return "drop";
        case FaultType::BurstDrop: return "burst_drop";
        case FaultType::Reorder:   return "reorder";
        case FaultType::Duplicate: return "duplicate";
    }
    return "unknown";
}

FaultInjector::FaultInjector(const FaultConfig& config)
    : config_(config),
      // xorshift must never start at 0; mix the seed so seed 0 still works.
      rng_state_(config.seed * 0x9E3779B97F4A7C15ULL + 1) {
    held_.reserve(64);
    log_.reserve(1 << 16);
}

// xorshift64*: tiny and fast, plenty random for fault injection.
double FaultInjector::nextUniform() {
    rng_state_ ^= rng_state_ >> 12;
    rng_state_ ^= rng_state_ << 25;
    rng_state_ ^= rng_state_ >> 27;
    uint64_t value = rng_state_ * 0x2545F4914F6CDD1DULL;
    return static_cast<double>(value >> 11) * (1.0 / 9007199254740992.0);  // 53 bits -> [0,1)
}

void FaultInjector::process(const SimPacket& packet, std::vector<SimPacket>& out) {
    out.clear();

    if (packet.control && !config_.fault_control) {
        sendNow(packet, out);
        return;
    }

    // Always draw the same four numbers, in the same order.
    double r_drop = nextUniform();
    double r_burst = nextUniform();
    double r_reorder = nextUniform();
    double r_duplicate = nextUniform();

    // 1. Burst drop (already in a burst, or starting one)
    if (burst_left_ > 0) {
        burst_left_--;
        dropped_++;
        log_.push_back({packet.sequence, packet.count, FaultType::BurstDrop});
        return;
    }
    if (config_.burst_length > 0 && r_burst < config_.burst_drop) {
        burst_left_ = config_.burst_length - 1;
        dropped_++;
        log_.push_back({packet.sequence, packet.count, FaultType::BurstDrop});
        return;
    }

    // 2. Random drop
    if (r_drop < config_.drop) {
        dropped_++;
        log_.push_back({packet.sequence, packet.count, FaultType::Drop});
        return;
    }

    // 3. Reorder: hold it back for a few packets
    if (config_.reorder_distance > 0 && r_reorder < config_.reorder) {
        reordered_++;
        log_.push_back({packet.sequence, packet.count, FaultType::Reorder});
        held_.push_back({packet, config_.reorder_distance});
        return;
    }

    // 4. Send (maybe twice)
    sendNow(packet, out);

    if (r_duplicate < config_.duplicate) {
        duplicated_++;
        log_.push_back({packet.sequence, packet.count, FaultType::Duplicate});
        out.push_back(packet);
    }
}

// Sends `packet`, then counts it against every held packet and releases the
// ones whose wait is over.
void FaultInjector::sendNow(const SimPacket& packet, std::vector<SimPacket>& out) {
    out.push_back(packet);

    std::size_t i = 0;
    while (i < held_.size()) {
        held_[i].remaining--;
        if (held_[i].remaining == 0) {
            out.push_back(held_[i].packet);
            held_.erase(held_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

void FaultInjector::flush(std::vector<SimPacket>& out) {
    out.clear();
    for (const auto& held : held_) {
        out.push_back(held.packet);
    }
    held_.clear();
}

bool FaultInjector::writeLog(const std::string& path) const {
    std::ofstream file(path);
    if (!file) {
        return false;
    }

    file << "sequence,count,fault\n";
    for (const auto& record : log_) {
        file << record.sequence << ',' << record.count << ',' << faultName(record.type) << '\n';
    }
    return static_cast<bool>(file);
}
