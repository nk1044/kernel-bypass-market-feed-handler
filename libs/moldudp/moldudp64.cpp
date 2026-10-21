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

    if (messages.size() > UINT16_MAX) {
        throw std::invalid_argument("Too many messages");
    }

    std::vector<uint8_t> packet(HEADER_SIZE, 0);

    std::copy(session.begin(), session.end(), packet.begin());

    write_be64(packet.data() + 10, sequenceNumber);

    write_be16(
        packet.data() + 18,
        static_cast<uint16_t>(messages.size())
    );

    for (const auto& msg : messages) {
        if (msg.size() > UINT16_MAX) {
            throw std::invalid_argument("Message too large");
        }

        if (packet.size() + 2 + msg.size() > MAX_PACKET_SIZE) {
            throw std::invalid_argument("MoldUDP64 packet exceeds 1452 bytes");
        }

        std::size_t offset = packet.size();
        packet.resize(offset + 2 + msg.size());

        write_be16(packet.data() + offset,
                   static_cast<uint16_t>(msg.size()));

        std::copy(msg.begin(), msg.end(), packet.begin() + offset + 2);
    }

    return packet;
}

}