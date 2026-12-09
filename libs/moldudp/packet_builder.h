#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "moldudp/moldudp64.h"

namespace moldudp {

// A MoldUDP64 session name: exactly 10 ASCII characters, right-padded with spaces.
using Session = std::array<char, SESSION_SIZE>;

// Pads (or cuts) `text` to 10 characters.
Session makeSession(std::string_view text);

// Builds one downstream packet in a fixed buffer that it owns.
//
// Unlike buildMoldPacket() (which returns a new std::vector each time), this
// never allocates, so the simulator can build millions of packets per second.
//
//   builder.reset(session, 1000);
//   while (builder.tryAppend(msg, len)) { ... next message ... }
//   builder.finish();            // writes the header
//   send(builder.data(), builder.size());
class PacketBuilder {
public:
    // max_messages: optional extra limit on messages per packet.
    explicit PacketBuilder(uint16_t max_messages = END_OF_SESSION_COUNT - 1);

    // Starts a new, empty packet whose first message has `first_sequence`.
    void reset(const Session& session, uint64_t first_sequence);

    // Appends one message (WITHOUT its 2-byte length prefix; the builder adds it).
    // Returns false, and leaves the packet unchanged, if it doesn't fit.
    bool tryAppend(const uint8_t* message, uint16_t length);

    // Writes the 20-byte header. Call once, after the last tryAppend().
    void finish();

    const uint8_t* data() const { return buffer_.data(); }
    std::size_t size() const { return size_; }
    uint16_t messageCount() const { return count_; }
    uint64_t firstSequence() const { return first_sequence_; }
    uint64_t nextSequence() const { return first_sequence_ + count_; }

private:
    std::array<uint8_t, MAX_PACKET_SIZE> buffer_ {};
    std::size_t size_ = HEADER_SIZE;
    uint16_t count_ = 0;
    uint16_t max_messages_;
    uint64_t first_sequence_ = 0;
    Session session_ {};
};

// Writes a 20-byte control packet into `out` and returns its size (20).
//   heartbeat:      count 0, sequence = next sequence the receiver should expect
//   end of session: count 0xFFFF
std::size_t buildHeartbeat(uint8_t* out, const Session& session, uint64_t next_sequence);
std::size_t buildEndOfSession(uint8_t* out, const Session& session, uint64_t next_sequence);

}  // namespace moldudp
