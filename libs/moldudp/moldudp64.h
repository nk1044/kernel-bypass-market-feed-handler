#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "common/byte_order.h"

namespace moldudp {

constexpr std::size_t HEADER_SIZE = 20;
constexpr std::size_t SESSION_SIZE = 10;
constexpr std::size_t SEQUENCE_SIZE = 8;
constexpr std::size_t DATA_LEN = 2;
constexpr std::size_t MAX_PACKET_SIZE = 1452;
constexpr uint16_t HEARTBEAT_COUNT = 0;
constexpr uint16_t END_OF_SESSION_COUNT = 0xFFFF;

std::vector<uint8_t> buildMoldPacket(
    const std::string& session,
    uint64_t sequenceNumber,
    const std::vector<std::vector<uint8_t>>& messages
);

enum class PacketKind {
    Data,
    Heartbeat,
    EndOfSession
};

enum class DecodeStatus {
    Ok,
    TooShort,
    BlockOverrun,
    TrailingBytes,
    CountMismatch,
    BadControlPacket
};

struct MessageView {
    const uint8_t* data = nullptr;
    uint16_t length = 0;
};

struct PacketView {
    std::string_view session;
    uint64_t sequence = 0;
    uint16_t count = 0;
    PacketKind kind = PacketKind::Data;

    // Points directly into the original packet.
    const uint8_t* blocks = nullptr;
    std::size_t blocks_size = 0;

    // Set offset to zero before iterating.
    // Returns false when all messages have been consumed.
    // Only valid on a view filled by a successful decodePacket(), which has
    // already checked that every block fits inside the packet.
    bool next(std::size_t& offset, MessageView& message) const {
        if (kind != PacketKind::Data || offset >= blocks_size) {
            return false;
        }

        uint16_t len = read_be16(blocks + offset);

        message.data = blocks + offset + DATA_LEN;
        message.length = len;

        offset += DATA_LEN + len;
        return true;
    }
};

// Decodes and validates the entire packet without copying.
// The input buffer must remain alive while PacketView is used.
DecodeStatus decodePacket(
    const uint8_t* data,
    std::size_t size,
    PacketView& out
);

} // namespace moldudp
