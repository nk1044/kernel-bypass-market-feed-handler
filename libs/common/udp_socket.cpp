#include "common/udp_socket.h"

#include <cerrno>
#include <stdexcept>
#include <system_error>

#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

[[noreturn]] void throwErrno(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
}

in_addr parseIp(const std::string& ip) {
    in_addr address {};
    if (inet_pton(AF_INET, ip.c_str(), &address) != 1) {
        throw std::invalid_argument("Invalid IPv4 address: '" + ip + "'");
    }
    return address;
}

void setIntOption(int fd, int level, int option, int value, const char* name) {
    if (setsockopt(fd, level, option, &value, sizeof(value)) != 0) {
        throwErrno(std::string("setsockopt ") + name);
    }
}

int getIntOption(int fd, int level, int option) {
    int value = 0;
    socklen_t length = sizeof(value);
    getsockopt(fd, level, option, &value, &length);
    return value;
}

}  // namespace

sockaddr_in makeAddress(const std::string& ip, uint16_t port) {
    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr = parseIp(ip);
    return address;
}

std::string addressToString(const sockaddr_in& address) {
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
    return std::string(text) + ":" + std::to_string(ntohs(address.sin_port));
}

UdpSocket::UdpSocket() {
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) {
        throwErrno("socket");
    }
}

UdpSocket::~UdpSocket() {
    close();
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept : fd_(other.fd_) {
    other.fd_ = -1;
}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        other.fd_ = -1;
    }
    return *this;
}

void UdpSocket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void UdpSocket::bind(const sockaddr_in& address) {
    if (::bind(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        throwErrno("bind " + addressToString(address));
    }
}

sockaddr_in UdpSocket::localAddress() const {
    sockaddr_in address {};
    socklen_t length = sizeof(address);
    getsockname(fd_, reinterpret_cast<sockaddr*>(&address), &length);
    return address;
}

void UdpSocket::setReuseAddress() {
    setIntOption(fd_, SOL_SOCKET, SO_REUSEADDR, 1, "SO_REUSEADDR");
#if defined(SO_REUSEPORT)
    setIntOption(fd_, SOL_SOCKET, SO_REUSEPORT, 1, "SO_REUSEPORT");
#endif
}

void UdpSocket::setNonBlocking() {
    int flags = fcntl(fd_, F_GETFL, 0);
    if (flags < 0 || fcntl(fd_, F_SETFL, flags | O_NONBLOCK) != 0) {
        throwErrno("fcntl O_NONBLOCK");
    }
}

void UdpSocket::setReceiveTimeoutMs(int milliseconds) {
    timeval timeout {};
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    if (setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0) {
        throwErrno("setsockopt SO_RCVTIMEO");
    }
}

int UdpSocket::setReceiveBuffer(int bytes) {
    setIntOption(fd_, SOL_SOCKET, SO_RCVBUF, bytes, "SO_RCVBUF");
    return getIntOption(fd_, SOL_SOCKET, SO_RCVBUF);
}

int UdpSocket::setSendBuffer(int bytes) {
    setIntOption(fd_, SOL_SOCKET, SO_SNDBUF, bytes, "SO_SNDBUF");
    return getIntOption(fd_, SOL_SOCKET, SO_SNDBUF);
}

void UdpSocket::joinMulticastGroup(const std::string& group, const std::string& interface_ip) {
    ip_mreq request {};
    request.imr_multiaddr = parseIp(group);
    request.imr_interface = parseIp(interface_ip);

    if (setsockopt(fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &request, sizeof(request)) != 0) {
        throwErrno("IP_ADD_MEMBERSHIP " + group + " on " + interface_ip);
    }
}

void UdpSocket::setMulticastInterface(const std::string& interface_ip) {
    in_addr address = parseIp(interface_ip);
    if (setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_IF, &address, sizeof(address)) != 0) {
        throwErrno("IP_MULTICAST_IF " + interface_ip);
    }
}

void UdpSocket::setMulticastTtl(int ttl) {
    // IP_MULTICAST_TTL takes an unsigned char on some systems (macOS).
    unsigned char value = static_cast<unsigned char>(ttl);
    if (setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_TTL, &value, sizeof(value)) != 0) {
        throwErrno("IP_MULTICAST_TTL");
    }
}

void UdpSocket::setMulticastLoop(bool enabled) {
    unsigned char value = enabled ? 1 : 0;
    if (setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_LOOP, &value, sizeof(value)) != 0) {
        throwErrno("IP_MULTICAST_LOOP");
    }
}

long UdpSocket::sendTo(const uint8_t* data, std::size_t size, const sockaddr_in& to) {
    return ::sendto(fd_, data, size, 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

long UdpSocket::receiveFrom(uint8_t* buffer, std::size_t capacity, sockaddr_in* from) {
    socklen_t length = sizeof(sockaddr_in);
    return ::recvfrom(fd_, buffer, capacity, 0, reinterpret_cast<sockaddr*>(from),
                      from ? &length : nullptr);
}
