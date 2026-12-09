#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "common/udp_socket.h"
#include "moldudp/packet_builder.h"

// The feed handler's side of retransmission: sends MoldUDP64 requests to the
// server (unicast) and receives the replies on the same socket.
//
// The socket is non-blocking, so the receive loop can check it for replies
// on every pass without ever waiting.
class RetransClient {
public:
    RetransClient(const std::string& local_addr, const std::string& server_addr, uint16_t server_port);

    // The session is only known after the first packet arrives.
    void setSession(const moldudp::Session& session) { session_ = session; }

    void request(uint64_t first, uint16_t count);

    // Returns the size of one waiting reply packet (copied into buffer()), or 0.
    std::size_t poll();
    const uint8_t* buffer() const { return buffer_.data(); }

    uint64_t requestsSent() const { return requests_; }
    uint64_t repliesReceived() const { return replies_; }

private:
    UdpSocket socket_;
    sockaddr_in server_ {};
    moldudp::Session session_ {};
    std::array<uint8_t, 2048> buffer_ {};
    uint64_t requests_ = 0;
    uint64_t replies_ = 0;
};
