#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sim_packet.h"

struct FaultConfig {
    double drop = 0.0;           // each packet dropped with this probability
    double burst_drop = 0.0;     // probability of starting a burst...
    uint32_t burst_length = 0;   // ...that drops this many packets in a row
    double reorder = 0.0;        // probability of holding a packet back...
    uint32_t reorder_distance = 0;  // ...until this many later packets were sent
    double duplicate = 0.0;      // probability of sending a packet twice
    uint64_t seed = 1;
    bool fault_control = false;  // also fault heartbeats / end-of-session (off by default)

    bool any() const {
        return drop > 0 || burst_drop > 0 || reorder > 0 || duplicate > 0;
    }
};

enum class FaultType { Drop, BurstDrop, Reorder, Duplicate };

struct FaultRecord {
    uint64_t sequence;  // first sequence of the faulted packet
    uint16_t count;     // messages in it
    FaultType type;
};

const char* faultName(FaultType type);

// Sits between the pacer and the sender and decides each packet's fate:
// send it, drop it, hold it back (reorder) or send it twice.
//
// Reproducible: one seeded random generator, and exactly FOUR random numbers
// are drawn for every data packet, whatever happens. So the same seed always
// gives the same faults, even if you change one probability.
class FaultInjector {
public:
    explicit FaultInjector(const FaultConfig& config);

    // Clears `out`, then fills it with the packets to send now (0, 1, 2 or more
    // if held packets are released).
    void process(const SimPacket& packet, std::vector<SimPacket>& out);

    // Releases every packet still held. Call before end-of-session.
    void flush(std::vector<SimPacket>& out);

    const std::vector<FaultRecord>& log() const { return log_; }
    bool writeLog(const std::string& path) const;

    uint64_t dropped() const { return dropped_; }
    uint64_t duplicated() const { return duplicated_; }
    uint64_t reordered() const { return reordered_; }
    std::size_t held() const { return held_.size(); }

private:
    double nextUniform();  // in [0, 1)
    void sendNow(const SimPacket& packet, std::vector<SimPacket>& out);

    struct Held {
        SimPacket packet;
        uint32_t remaining;  // packets still to be sent before this one goes
    };

    FaultConfig config_;
    uint64_t rng_state_;
    uint32_t burst_left_ = 0;
    std::vector<Held> held_;
    std::vector<FaultRecord> log_;

    uint64_t dropped_ = 0;
    uint64_t duplicated_ = 0;
    uint64_t reordered_ = 0;
};
