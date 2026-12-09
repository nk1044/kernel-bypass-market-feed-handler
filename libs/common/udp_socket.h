#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <netinet/in.h>

// Small wrapper around a UDP socket file descriptor, plus the socket options
// the simulator and the feed handler need. Set-up functions throw
// std::system_error on failure (set-up is never on the hot path).
//
// Only the receive paths and the simulator's sender / retransmission server
// use sockets; everything else in the project is network-free.

// "10.10.0.1", 30001 -> sockaddr_in. Throws std::invalid_argument on a bad IP.
sockaddr_in makeAddress(const std::string& ip, uint16_t port);

// "10.10.0.1:30001" style text, for log messages.
std::string addressToString(const sockaddr_in& address);

class UdpSocket {
public:
    // Creates a new IPv4 UDP socket.
    UdpSocket();
    ~UdpSocket();

    // Owns a file descriptor: can be moved, not copied.
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    int fd() const { return fd_; }

    void bind(const sockaddr_in& address);
    sockaddr_in localAddress() const;   // useful after binding to port 0

    // --- general options ---
    void setReuseAddress();
    void setNonBlocking();
    void setReceiveTimeoutMs(int milliseconds);

    // Asks for `bytes` and returns what the kernel really gave (it may cap it
    // at net.core.rmem_max, and Linux reports double the requested value).
    int setReceiveBuffer(int bytes);
    int setSendBuffer(int bytes);

    // --- multicast receive ---
    // Join `group` on the interface that has address `interface_ip`.
    void joinMulticastGroup(const std::string& group, const std::string& interface_ip);

    // --- multicast send ---
    void setMulticastInterface(const std::string& interface_ip);
    void setMulticastTtl(int ttl);
    void setMulticastLoop(bool enabled);

    // --- data ---
    // Returns bytes sent / received, or -1 (check errno).
    long sendTo(const uint8_t* data, std::size_t size, const sockaddr_in& to);
    long receiveFrom(uint8_t* buffer, std::size_t capacity, sockaddr_in* from);

    void close();

private:
    int fd_ = -1;
};
