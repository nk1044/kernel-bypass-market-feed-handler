#pragma once

#include <cstddef>
#include <cstdint>

#include "moldudp/packet_builder.h"

namespace moldudp {

// Retransmission request (receiver -> retransmission server, unicast UDP):
//
//   offset 0   10 bytes  session
//   offset 10   8 bytes  first sequence number wanted
//   offset 18   2 bytes  number of messages wanted
//
// The server answers with normal downstream packets sent back to the requester.
constexpr std::size_t REQUEST_SIZE = 20;

struct Request {
    Session session {};
    uint64_t sequence = 0;
    uint16_t count = 0;
};

// Writes exactly REQUEST_SIZE bytes into `out`.
void encodeRequest(const Request& request, uint8_t* out);

// Returns false unless `size` is exactly REQUEST_SIZE.
bool decodeRequest(const uint8_t* data, std::size_t size, Request& out);

}  // namespace moldudp
