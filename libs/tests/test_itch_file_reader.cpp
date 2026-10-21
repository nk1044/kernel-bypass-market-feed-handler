
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <system_error>

#include "common/byte_order.h"
#include "common/itch_file_reader.h"

namespace fs = std::filesystem;

class ItchFileReaderTest : public ::testing::Test {
protected:
    fs::path path;

    void SetUp() override {
        path = fs::temp_directory_path() /
            ("itch_reader_test_" +
             std::to_string(counter++) + ".bin");
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove(path, ec);
    }

    static inline int counter = 0;

    void writeFile(const std::vector<uint8_t>& bytes) {
        std::ofstream file(path, std::ios::binary);
        ASSERT_TRUE(file.is_open());

        file.write(
            reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size())
        );

        ASSERT_TRUE(file.good() || file.eof());
    }

    // Creates a fake ITCH message with:
    // type (1 byte), locate (2), tracking (2), timestamp (6),
    // and optional extra payload bytes.
    std::vector<uint8_t> makeMessage(
        uint8_t type,
        uint16_t locate,
        uint16_t tracking,
        uint64_t timestamp,
        std::size_t extraBytes = 0
    ) {
        std::vector<uint8_t> payload;

        payload.push_back(type);

        payload.push_back(locate >> 8);
        payload.push_back(locate & 0xFF);

        payload.push_back(tracking >> 8);
        payload.push_back(tracking & 0xFF);

        for (int i = 5; i >= 0; --i) {
            payload.push_back(
                static_cast<uint8_t>(timestamp >> (i * 8))
            );
        }

        payload.insert(payload.end(), extraBytes, 0xAA);

        std::vector<uint8_t> message;

        uint16_t len = static_cast<uint16_t>(payload.size());

        message.push_back(len >> 8);
        message.push_back(len & 0xFF);

        message.insert(
            message.end(), payload.begin(), payload.end()
        );

        return message;
    }

    void append(
        std::vector<uint8_t>& file,
        const std::vector<uint8_t>& message
    ) {
        file.insert(file.end(), message.begin(), message.end());
    }
};

// 1. Walk several messages of different lengths in order.

TEST_F(ItchFileReaderTest, ReadsMultipleMessagesInOrder) {
    std::vector<uint8_t> bytes;

    auto m1 = makeMessage('A', 1, 10, 1000);
    auto m2 = makeMessage('B', 2, 20, 2000, 5);
    auto m3 = makeMessage('C', 3, 30, 3000, 10);

    append(bytes, m1);
    append(bytes, m2);
    append(bytes, m3);

    writeFile(bytes);

    ItchFileReader reader(path.string());

    EXPECT_EQ(reader.size(), bytes.size());
    ASSERT_NE(reader.data(), nullptr);

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    std::size_t offset = 0;

    // First message
    ASSERT_TRUE(reader.readMessage(offset, message, length, error))
        << error;

    EXPECT_EQ(message[0], 'A');
    EXPECT_EQ(length, 11);
    EXPECT_EQ(read_be48(message + 5), 1000);

    offset += 2 + length;
    EXPECT_EQ(offset, m1.size());

    // Second message
    ASSERT_TRUE(reader.readMessage(offset, message, length, error))
        << error;

    EXPECT_EQ(message[0], 'B');
    EXPECT_EQ(length, 16);
    EXPECT_EQ(read_be48(message + 5), 2000);

    offset += 2 + length;
    EXPECT_EQ(offset, m1.size() + m2.size());

    // Third message
    ASSERT_TRUE(reader.readMessage(offset, message, length, error))
        << error;

    EXPECT_EQ(message[0], 'C');
    EXPECT_EQ(length, 21);
    EXPECT_EQ(read_be48(message + 5), 3000);

    offset += 2 + length;
    EXPECT_EQ(offset, bytes.size());
}

// 2. Read a message directly from an offset in the middle.

TEST_F(ItchFileReaderTest, ReadsMessageAtMiddleOffset) {
    std::vector<uint8_t> bytes;

    auto m1 = makeMessage('A', 1, 10, 1000);
    auto m2 = makeMessage('B', 2, 20, 2000, 4);
    auto m3 = makeMessage('C', 3, 30, 3000);

    append(bytes, m1);
    append(bytes, m2);
    append(bytes, m3);

    writeFile(bytes);

    ItchFileReader reader(path.string());

    std::size_t offset = m1.size();

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    ASSERT_TRUE(reader.readMessage(offset, message, length, error))
        << error;

    EXPECT_EQ(message[0], 'B');
    EXPECT_EQ(length, 15);
    EXPECT_EQ(read_be48(message + 5), 2000);
}

// 3. Empty file.

TEST_F(ItchFileReaderTest, HandlesEmptyFile) {
    writeFile({});

    ItchFileReader reader(path.string());

    EXPECT_EQ(reader.size(), 0);
    EXPECT_EQ(reader.data(), nullptr);

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    EXPECT_FALSE(reader.readMessage(0, message, length, error));
    EXPECT_FALSE(error.empty());
}

// 4. File does not exist.

TEST_F(ItchFileReaderTest, ThrowsWhenFileDoesNotExist) {
    EXPECT_THROW(
        ItchFileReader reader(path.string()),
        std::system_error
    );
}

// 5. Truncated message: header says 11 bytes,
// but only 5 payload bytes are present.

TEST_F(ItchFileReaderTest, DetectsTruncatedMessage) {
    std::vector<uint8_t> bytes = {
        0x00, 0x0B, // Declared payload length: 11
        'A', 0x00, 0x01
    };

    writeFile(bytes);

    ItchFileReader reader(path.string());

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    EXPECT_FALSE(reader.readMessage(0, message, length, error));
    EXPECT_NE(error.find("Incomplete message"), std::string::npos);
}

// 6. Zero-length message.

TEST_F(ItchFileReaderTest, DetectsZeroLengthMessage) {
    writeFile({0x00, 0x00});

    ItchFileReader reader(path.string());

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    EXPECT_FALSE(reader.readMessage(0, message, length, error));
    EXPECT_NE(error.find("length 0"), std::string::npos);
}

// 7. Message shorter than 11 bytes.

TEST_F(ItchFileReaderTest, DetectsMessageShorterThan11Bytes) {
    writeFile({
        0x00, 0x0A, // Payload length: 10
        'A', 0x00, 0x01, 0x00, 0x02,
        0x00, 0x00, 0x00, 0x00, 0x00
    });

    ItchFileReader reader(path.string());

    const uint8_t* message = nullptr;
    uint16_t length = 0;
    std::string error;

    EXPECT_FALSE(reader.readMessage(0, message, length, error));
    EXPECT_NE(error.find("too short"), std::string::npos);
}
