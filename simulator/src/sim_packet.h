#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "moldudp/moldudp64.h"

// One packet inside the simulator, with its bytes in a fixed-size array.
// The fault injector has to hold some packets back (reorder), so it needs
// its own copy; a fixed array means no heap allocation per packet.
struct SimPacket {
    std::array<uint8_t, moldudp::MAX_PACKET_SIZE> bytes {};
    uint16_t size = 0;
    uint64_t sequence = 0;  // first sequence number in the packet
    uint16_t count = 0;     // messages in the packet
    bool control = false;   // heartbeat or end-of-session

    void set(const uint8_t* data, std::size_t length, uint64_t first_sequence,
             uint16_t message_count, bool is_control) {
        std::memcpy(bytes.data(), data, length);
        size = static_cast<uint16_t>(length);
        sequence = first_sequence;
        count = message_count;
        control = is_control;
    }
};
