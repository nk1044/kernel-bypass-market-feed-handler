#include "common/itch_file_reader.h"
#include "common/byte_order.h"

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <system_error>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

ItchFileReader::ItchFileReader(const std::string& path) : data_(nullptr), size_(0) {

    int fd = open(path.c_str(), O_RDONLY);
    if(fd == -1){
        throw std::system_error(
            errno, std::generic_category(),
            "Failed to open file '" + path + "'"
        );
    }

    struct stat st {};

    if(fstat(fd, &st) == -1){
        int error = errno;
        close(fd);
        throw std::system_error(
            error, std::generic_category(),
            "Failed to get file size for '" + path + "'"
        );
    }

    if(st.st_size < 0){
        close(fd);
        throw std::runtime_error("Invalid file size: " + path);
    }

    size_ = static_cast<std::size_t>(st.st_size);

    // mmap cannot map an empty file.
    if(size_ == 0){
        close(fd);
        return;
    }

    void* mapped = mmap(
        nullptr, size_,
        PROT_READ, MAP_PRIVATE,
        fd, 0
    );

    int mmap_error = errno;
    close(fd);

    if (mapped == MAP_FAILED) {
        size_ = 0;
        throw std::system_error(
            mmap_error, std::generic_category(),
            "Failed to map file '" + path + "'"
        );
    }

    data_ = static_cast<const uint8_t*>(mapped);

    madvise(
        const_cast<uint8_t*>(data_),
        size_,
        MADV_SEQUENTIAL
    );
}

ItchFileReader::~ItchFileReader() {
    if (data_ != nullptr) {
        munmap(const_cast<uint8_t*>(data_), size_);
    }
}

const uint8_t* ItchFileReader::data() const {
    return data_;
}

std::size_t ItchFileReader::size() const {
    return size_;
}

bool ItchFileReader::readMessage(
    std::size_t offset,
    const uint8_t*& message,
    uint16_t& length,
    std::string& error
) const {
    message = nullptr;
    length = 0;
    error.clear();

    if (offset > size_ || size_ - offset < 2) {
        error = "Incomplete message length at offset " +
                std::to_string(offset);
        return false;
    }

    uint16_t len = read_be16(data_ + offset);

    if (len == 0) {
        error = "Invalid message length 0 at offset " +
                std::to_string(offset);
        return false;
    }

    if (len < 11) {
        error = "Message too short for timestamp at offset " +
                std::to_string(offset);
        return false;
    }

    if (size_ - offset - 2 < len) {
        error = "Incomplete message at offset " +
                std::to_string(offset);
        return false;
    }

    message = data_ + offset + 2;
    length = len;

    return true;
}