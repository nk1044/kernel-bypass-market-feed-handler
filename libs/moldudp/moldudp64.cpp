#include "moldudp/moldudp64.h"
#include "common/byte_order.h"

#include <algorithm>
#include <stdexcept>

namespace moldudp {

std::vector<uint8_t> buildMoldPacket(
    const std::string& session,
    uint64_t sequenceNumber,
    const std::vector<std::vector<uint8_t>>& messages
) {
    if (session.size() != SESSION_SIZE) {
        throw std::invalid_argument("Session must be exactly 10 bytes");
    }

    // 0xFFFF is reserved for end-of-session, so a data packet holds at most 0xFFFE.
    if (messages.size() >= END_OF_SESSION_COUNT) {
        throw std::invalid_argument("Too many messages");
    }

    std::vector<uint8_t> packet(HEADER_SIZE, 0);

    std::copy(session.begin(), session.end(), packet.begin());

    write_be64(packet.data() + SESSION_SIZE, sequenceNumber);

    write_be16(
        packet.data() + SESSION_SIZE + SEQUENCE_SIZE,
        static_cast<uint16_t>(messages.size())
    );

    for (const auto& msg : messages) {
        if (msg.size() > UINT16_MAX) {
            throw std::invalid_argument("Message too large");
        }

        if (packet.size() + DATA_LEN + msg.size() > MAX_PACKET_SIZE) {
            throw std::invalid_argument("MoldUDP64 packet exceeds 1452 bytes");
        }

        std::size_t offset = packet.size();
        packet.resize(offset + DATA_LEN + msg.size());

        write_be16(packet.data() + offset,
                   static_cast<uint16_t>(msg.size()));

        std::copy(msg.begin(), msg.end(), packet.begin() + offset + DATA_LEN);
    }

    return packet;
}

DecodeStatus decodePacket(
    const uint8_t* data,
    std::size_t size,
    PacketView& out
) {
    out = {};

    if (data == nullptr || size < HEADER_SIZE) {
        return DecodeStatus::TooShort;
    }

    out.session = std::string_view(
        reinterpret_cast<const char*>(data),
        SESSION_SIZE
    );

    out.sequence = read_be64(data + SESSION_SIZE);
    out.count = read_be16(data + SESSION_SIZE + SEQUENCE_SIZE);

    if (out.count == HEARTBEAT_COUNT || out.count == END_OF_SESSION_COUNT) {
        if (size != HEADER_SIZE) {
            out = {};
            return DecodeStatus::BadControlPacket;
        }

        out.kind = (out.count == HEARTBEAT_COUNT)
            ? PacketKind::Heartbeat
            : PacketKind::EndOfSession;

        return DecodeStatus::Ok;
    }

    out.kind = PacketKind::Data;
    out.blocks = data + HEADER_SIZE;
    out.blocks_size = size - HEADER_SIZE;

    std::size_t offset = 0;

    for (std::size_t i = 0; i < out.count; ++i) {
        // Not enough bytes for the next length prefix.
        if (out.blocks_size - offset < DATA_LEN) {
            out = {};
            return DecodeStatus::CountMismatch;
        }

        uint16_t len = read_be16(out.blocks + offset);

        offset += DATA_LEN;

        // The message payload extends beyond the packet.
        if (len > out.blocks_size - offset) {
            out = {};
            return DecodeStatus::BlockOverrun;
        }

        offset += len;
    }

    // All declared messages were read, but extra bytes remain.
    if (offset != out.blocks_size) {
        out = {};
        return DecodeStatus::TrailingBytes;
    }

    return DecodeStatus::Ok;
}

}
