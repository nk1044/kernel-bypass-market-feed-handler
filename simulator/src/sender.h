#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <netinet/in.h>

#include "common/udp_socket.h"
#include "sim_packet.h"

struct SenderConfig {
    std::string group = "239.1.1.1";         // destination (multicast group)
    uint16_t port = 30001;
    std::string interface_addr = "10.10.0.1";  // send out of this interface
    int ttl = 1;                               // never leave the local link
    bool loop = false;                         // don't echo to our own host
    int send_buffer = 8 * 1024 * 1024;
};

// Puts packets on the wire. Never silently drops: temporary errors
// (EINTR, ENOBUFS, EAGAIN) are retried and counted.
class Sender {
public:
    explicit Sender(const SenderConfig& config);

    // Sends one packet. Returns false only on a hard error (see lastError()).
    bool send(const uint8_t* data, std::size_t size);

    // Sends many packets. On Linux this uses sendmmsg (up to 64 per system
    // call); elsewhere it falls back to one send() per packet.
    bool sendBatch(const std::vector<SimPacket>& packets);

    uint64_t packetsSent() const { return packets_sent_; }
    uint64_t bytesSent() const { return bytes_sent_; }
    uint64_t retries() const { return retries_; }
    int actualSendBuffer() const { return actual_send_buffer_; }
    const std::string& lastError() const { return last_error_; }

private:
    bool handleError(int error);

    UdpSocket socket_;
    sockaddr_in destination_ {};
    int actual_send_buffer_ = 0;

    uint64_t packets_sent_ = 0;
    uint64_t bytes_sent_ = 0;
    uint64_t retries_ = 0;
    std::string last_error_;
};
