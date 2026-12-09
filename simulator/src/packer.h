#pragma once

#include <cstdint>
#include <string>

#include "common/itch_file_reader.h"
#include "moldudp/packet_builder.h"

class History;

struct PackerConfig {
    // Extra limit on messages per packet (0 = only the 1452-byte size limit).
    uint16_t max_messages_per_packet = 0;

    // Timed modes only: messages share a packet only if their ITCH timestamps
    // are within this many ns of the packet's first message. Packing a later
    // message into an earlier packet would send it too early.
    bool timed = false;
    uint64_t batch_window_ns = 0;

    // Stop after this many messages (quick tests).
    uint64_t limit_messages = UINT64_MAX;
};

// What the packer tells the rest of the simulator about each packet.
struct PacketInfo {
    uint64_t first_sequence = 0;
    uint16_t count = 0;
    uint64_t first_timestamp = 0;  // ITCH timestamp of the first message (ns since midnight)
    uint64_t file_offset = 0;      // where the first message's length prefix is
};

// Turns the file's message stream into MoldUDP64 packets.
//
// Sequence numbers start at 1, and the Nth message of the file gets sequence N.
// The packet bytes are written into a PacketBuilder the caller owns, so the
// caller decides where packets live (no allocation here).
class Packer {
public:
    Packer(const ItchFileReader& reader, const moldudp::Session& session,
           PackerConfig config, History* history = nullptr);

    // Builds the next packet into `builder` (header written, ready to send).
    // Returns false at the end of the file, at the message limit, or on a
    // framing error (see error()).
    bool next(moldudp::PacketBuilder& builder, PacketInfo& info);

    uint64_t nextSequence() const { return next_sequence_; }
    uint64_t messagesPacked() const { return next_sequence_ - 1; }
    bool failed() const { return failed_; }
    const std::string& error() const { return error_; }

private:
    const ItchFileReader& reader_;
    moldudp::Session session_;
    PackerConfig config_;
    History* history_;

    uint64_t offset_ = 0;
    uint64_t next_sequence_ = 1;
    bool failed_ = false;
    std::string error_;
};
