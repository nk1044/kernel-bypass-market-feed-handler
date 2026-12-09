#pragma once

// Test helper: writes a small, fake ITCH file to a temp directory.
// Message i (counting from 1) has a known type, length and timestamp, so tests
// can check every packet and every retransmitted message byte for byte.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

struct SyntheticMessage {
    uint64_t offset;            // file offset of the 2-byte length prefix
    std::vector<uint8_t> bytes; // the message itself (no prefix)
    uint64_t timestamp;
};

class SyntheticFile {
public:
    // `count` messages. Lengths cycle through real ITCH sizes; timestamps go
    // up by `ts_step` ns every `same_ts` messages.
    SyntheticFile(std::size_t count, uint64_t ts_step = 1000, std::size_t same_ts = 1) {
        static int counter = 0;
        path_ = std::filesystem::temp_directory_path() /
                ("sim_synthetic_" + std::to_string(counter++) + ".itch");

        const uint16_t lengths[] = {36, 19, 35, 31, 23, 12, 39, 50};
        const char types[] = {'A', 'D', 'U', 'E', 'X', 'S', 'R', 'I'};

        std::vector<uint8_t> file;
        uint64_t timestamp = 1'000'000;

        for (std::size_t i = 0; i < count; ++i) {
            if (i > 0 && i % same_ts == 0) {
                timestamp += ts_step;
            }

            uint16_t length = lengths[i % 8];
            std::vector<uint8_t> msg(length, 0);
            msg[0] = static_cast<uint8_t>(types[i % 8]);

            // Bytes 1..4: the message number, so every message is unique.
            for (int b = 0; b < 4; ++b) {
                msg[static_cast<std::size_t>(1 + b)] = static_cast<uint8_t>((i + 1) >> (8 * (3 - b)));
            }
            // Bytes 5..10: 48-bit big-endian timestamp.
            for (int b = 0; b < 6; ++b) {
                msg[static_cast<std::size_t>(5 + b)] = static_cast<uint8_t>(timestamp >> (8 * (5 - b)));
            }

            messages_.push_back({file.size(), msg, timestamp});

            file.push_back(static_cast<uint8_t>(length >> 8));
            file.push_back(static_cast<uint8_t>(length & 0xFF));
            file.insert(file.end(), msg.begin(), msg.end());
        }

        std::ofstream out(path_, std::ios::binary);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    }

    ~SyntheticFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    std::string path() const { return path_.string(); }

    // Message with sequence number `seq` (1-based).
    const SyntheticMessage& message(uint64_t seq) const { return messages_[seq - 1]; }
    std::size_t count() const { return messages_.size(); }

private:
    std::filesystem::path path_;
    std::vector<SyntheticMessage> messages_;
};
