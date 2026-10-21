#pragma once
#include <cstdint>
#include <cstddef>
#include <string>

class ItchFileReader {
public:
    explicit ItchFileReader(const std::string& path);
    ~ItchFileReader();

    ItchFileReader(const ItchFileReader&) = delete;
    ItchFileReader& operator=(const ItchFileReader&) = delete;

    const uint8_t* data() const;
    std::size_t size() const;

private:
    const uint8_t* data_;
    std::size_t size_;
};