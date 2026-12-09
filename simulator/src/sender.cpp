#include "sender.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

#include <sys/socket.h>
#include <sys/uio.h>

#include "common/arch/cpu.h"

Sender::Sender(const SenderConfig& config)
    : destination_(makeAddress(config.group, config.port)) {
    socket_.setMulticastInterface(config.interface_addr);
    socket_.setMulticastTtl(config.ttl);
    socket_.setMulticastLoop(config.loop);
    actual_send_buffer_ = socket_.setSendBuffer(config.send_buffer);

    // Bind to the interface address so every packet has a fixed source.
    socket_.bind(makeAddress(config.interface_addr, 0));
}

// Returns true if the send should be retried, false on a hard error.
bool Sender::handleError(int error) {
    if (error == EINTR) {
        return true;
    }

    if (error == ENOBUFS || error == EAGAIN || error == EWOULDBLOCK) {
        // The socket/NIC queue is full: wait a moment, then retry.
        retries_++;
        std::this_thread::sleep_for(std::chrono::microseconds(10));
        return true;
    }

    last_error_ = std::strerror(error);
    return false;
}

bool Sender::send(const uint8_t* data, std::size_t size) {
    while (true) {
        long sent = socket_.sendTo(data, size, destination_);
        if (sent >= 0) {
            packets_sent_++;
            bytes_sent_ += size;
            return true;
        }
        if (!handleError(errno)) {
            return false;
        }
    }
}

bool Sender::sendBatch(const std::vector<SimPacket>& packets) {
#if defined(__linux__)
    constexpr std::size_t BATCH = 64;
    mmsghdr messages[BATCH];
    iovec vectors[BATCH];

    std::size_t done = 0;
    while (done < packets.size()) {
        std::size_t n = std::min(BATCH, packets.size() - done);

        for (std::size_t i = 0; i < n; ++i) {
            const SimPacket& packet = packets[done + i];
            vectors[i].iov_base = const_cast<uint8_t*>(packet.bytes.data());
            vectors[i].iov_len = packet.size;

            std::memset(&messages[i], 0, sizeof(mmsghdr));
            messages[i].msg_hdr.msg_name = &destination_;
            messages[i].msg_hdr.msg_namelen = sizeof(destination_);
            messages[i].msg_hdr.msg_iov = &vectors[i];
            messages[i].msg_hdr.msg_iovlen = 1;
        }

        int sent = sendmmsg(socket_.fd(), messages, static_cast<unsigned>(n), 0);
        if (sent < 0) {
            if (!handleError(errno)) {
                return false;
            }
            continue;
        }

        for (int i = 0; i < sent; ++i) {
            bytes_sent_ += packets[done + static_cast<std::size_t>(i)].size;
        }
        packets_sent_ += static_cast<uint64_t>(sent);
        done += static_cast<std::size_t>(sent);
    }
    return true;
#else
    for (const auto& packet : packets) {
        if (!send(packet.bytes.data(), packet.size)) {
            return false;
        }
    }
    return true;
#endif
}
