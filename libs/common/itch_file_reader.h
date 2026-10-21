#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

class ItchFileReader {
public:
    explicit ItchFileReader(const std::string& path);
    ~ItchFileReader();

    // Disable copying to prevent double munmap.
    ItchFileReader(const ItchFileReader&) = delete;
    ItchFileReader& operator=(const ItchFileReader&) = delete;

    bool readMessage(
        std::size_t offset,
        const uint8_t*& message,
        uint16_t& length,
        std::string& error
    ) const;

    const uint8_t* data() const;
    std::size_t size() const;

private:
    const uint8_t* data_;
    std::size_t size_;
};