#include "moldudp/packet_builder.h"
#include "common/byte_order.h"

#include <cstring>

namespace moldudp {

namespace {

void writeHeader(uint8_t* out, const Session& session, uint64_t sequence, uint16_t count) {
    std::memcpy(out, session.data(), SESSION_SIZE);
    write_be64(out + SESSION_SIZE, sequence);
    write_be16(out + SESSION_SIZE + SEQUENCE_SIZE, count);
}

}  // namespace

Session makeSession(std::string_view text) {
    Session session;
    session.fill(' ');

    for (std::size_t i = 0; i < SESSION_SIZE && i < text.size(); ++i) {
        session[i] = text[i];
    }

    return session;
}

PacketBuilder::PacketBuilder(uint16_t max_messages)
    : max_messages_(max_messages == 0 || max_messages >= END_OF_SESSION_COUNT
                        ? static_cast<uint16_t>(END_OF_SESSION_COUNT - 1)
                        : max_messages) {}

void PacketBuilder::reset(const Session& session, uint64_t first_sequence) {
    session_ = session;
    first_sequence_ = first_sequence;
    count_ = 0;
    size_ = HEADER_SIZE;
}

bool PacketBuilder::tryAppend(const uint8_t* message, uint16_t length) {
    if (count_ >= max_messages_) {
        return false;
    }

    if (size_ + DATA_LEN + length > MAX_PACKET_SIZE) {
        return false;
    }

    write_be16(buffer_.data() + size_, length);
    std::memcpy(buffer_.data() + size_ + DATA_LEN, message, length);

    size_ += DATA_LEN + length;
    ++count_;
    return true;
}

void PacketBuilder::finish() {
    writeHeader(buffer_.data(), session_, first_sequence_, count_);
}

std::size_t buildHeartbeat(uint8_t* out, const Session& session, uint64_t next_sequence) {
    writeHeader(out, session, next_sequence, HEARTBEAT_COUNT);
    return HEADER_SIZE;
}

std::size_t buildEndOfSession(uint8_t* out, const Session& session, uint64_t next_sequence) {
    writeHeader(out, session, next_sequence, END_OF_SESSION_COUNT);
    return HEADER_SIZE;
}

}  // namespace moldudp
