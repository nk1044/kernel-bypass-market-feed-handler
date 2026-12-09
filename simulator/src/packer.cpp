#include "packer.h"
#include "history.h"

#include "common/byte_order.h"

namespace {

uint64_t messageTimestamp(const uint8_t* message) {
    return read_be48(message + 5);
}

}  // namespace

Packer::Packer(const ItchFileReader& reader, const moldudp::Session& session,
               PackerConfig config, History* history)
    : reader_(reader), session_(session), config_(config), history_(history) {}

bool Packer::next(moldudp::PacketBuilder& builder, PacketInfo& info) {
    if (failed_ || offset_ >= reader_.size() || messagesPacked() >= config_.limit_messages) {
        return false;
    }

    builder.reset(session_, next_sequence_);

    info.first_sequence = next_sequence_;
    info.file_offset = offset_;

    while (offset_ < reader_.size() && messagesPacked() < config_.limit_messages) {
        const uint8_t* message = nullptr;
        uint16_t length = 0;

        if (!reader_.readMessage(offset_, message, length, error_)) {
            failed_ = true;
            break;
        }

        uint64_t timestamp = messageTimestamp(message);

        if (builder.messageCount() == 0) {
            info.first_timestamp = timestamp;
        } else {
            if (config_.max_messages_per_packet != 0 &&
                builder.messageCount() >= config_.max_messages_per_packet) {
                break;
            }
            if (config_.timed && timestamp - info.first_timestamp > config_.batch_window_ns) {
                break;
            }
        }

        if (!builder.tryAppend(message, length)) {
            break;  // packet full
        }

        if (history_ != nullptr) {
            history_->recordMessage(next_sequence_, offset_);
        }

        offset_ += 2 + length;
        ++next_sequence_;
    }

    if (builder.messageCount() == 0) {
        return false;
    }

    builder.finish();
    info.count = builder.messageCount();
    return true;
}
