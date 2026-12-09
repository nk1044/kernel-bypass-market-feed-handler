#include "moldudp/request.h"
#include "common/byte_order.h"

#include <cstring>

namespace moldudp {

void encodeRequest(const Request& request, uint8_t* out) {
    std::memcpy(out, request.session.data(), SESSION_SIZE);
    write_be64(out + SESSION_SIZE, request.sequence);
    write_be16(out + SESSION_SIZE + SEQUENCE_SIZE, request.count);
}

bool decodeRequest(const uint8_t* data, std::size_t size, Request& out) {
    if (data == nullptr || size != REQUEST_SIZE) {
        return false;
    }

    std::memcpy(out.session.data(), data, SESSION_SIZE);
    out.sequence = read_be64(data + SESSION_SIZE);
    out.count = read_be16(data + SESSION_SIZE + SEQUENCE_SIZE);
    return true;
}

}  // namespace moldudp
