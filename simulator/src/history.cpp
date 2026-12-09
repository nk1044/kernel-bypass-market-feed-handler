#include "history.h"

#include <string>

namespace {

// Smallest framed ITCH message: 2-byte length + 12-byte System Event.
constexpr uint64_t MIN_FRAMED_MESSAGE = 14;

}  // namespace

History::History(const ItchFileReader& reader)
    : reader_(reader),
      checkpoints_(reader.size() / MIN_FRAMED_MESSAGE / STRIDE + 1, 0) {}

bool History::find(uint64_t sequence, uint64_t& file_offset) const {
    if (sequence == 0 || sequence > highestSequence()) {
        return false;
    }

    uint64_t index = (sequence - 1) / STRIDE;
    if (index >= checkpoints_.size()) {
        return false;
    }

    uint64_t offset = checkpoints_[index];
    uint64_t steps = (sequence - 1) % STRIDE;

    for (uint64_t i = 0; i < steps; ++i) {
        const uint8_t* message = nullptr;
        uint16_t length = 0;
        std::string error;

        if (!reader_.readMessage(offset, message, length, error)) {
            return false;
        }
        offset += 2 + length;
    }

    file_offset = offset;
    return true;
}
