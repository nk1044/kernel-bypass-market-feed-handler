#include "recv/socket_source.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <stdexcept>

#include <sys/socket.h>
#include <sys/uio.h>

#include "common/arch/cpu.h"

namespace rx {

const char* socketModeName(SocketMode mode) {
    switch (mode) {
        case SocketMode::Blocking:       return "blocking";
        case SocketMode::Recvmmsg:       return "recvmmsg";
        case SocketMode::BusyPoll:       return "busypoll";
        case SocketMode::KernelBusyPoll: return "kbusypoll";
    }
    return "unknown";
}

namespace {

// Reads the SO_TIMESTAMPNS control message (kernel receive time), if any.
uint64_t kernelTimestamp(msghdr& header) {
#if defined(__linux__) && defined(SO_TIMESTAMPNS)
    for (cmsghdr* c = CMSG_FIRSTHDR(&header); c != nullptr; c = CMSG_NXTHDR(&header, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SO_TIMESTAMPNS) {
            timespec ts {};
            std::memcpy(&ts, CMSG_DATA(c), sizeof(ts));
            return static_cast<uint64_t>(ts.tv_sec) * 1'000'000'000ULL +
                   static_cast<uint64_t>(ts.tv_nsec);
        }
    }
#else
    (void)header;
#endif
    return 0;
}

}  // namespace

SocketSource::SocketSource(const SocketSourceConfig& config)
    : config_(config),
      buffers_(static_cast<std::size_t>(config.batch < 1 ? 1 : config.batch)),
      controls_(buffers_.size()) {
    socket_.setReuseAddress();

    // Binding to the GROUP address (not 0.0.0.0) means this socket only gets
    // packets for this group, not other traffic to the same port.
#if defined(__linux__)
    socket_.bind(makeAddress(config.group, config.port));
#else
    socket_.bind(makeAddress("0.0.0.0", config.port));
#endif
    socket_.joinMulticastGroup(config.group, config.interface_addr);
    actual_receive_buffer_ = socket_.setReceiveBuffer(config.receive_buffer);

    if (config.mode == SocketMode::BusyPoll) {
        socket_.setNonBlocking();
    } else {
        socket_.setReceiveTimeoutMs(config.timeout_ms);
    }

#if defined(__linux__) && defined(SO_TIMESTAMPNS)
    if (config.kernel_timestamps) {
        int on = 1;
        setsockopt(socket_.fd(), SOL_SOCKET, SO_TIMESTAMPNS, &on, sizeof(on));
    }
#endif

#if defined(__linux__) && defined(SO_BUSY_POLL)
    if (config.mode == SocketMode::KernelBusyPoll) {
        int usec = config.busy_poll_us;
        busy_poll_enabled_ =
            setsockopt(socket_.fd(), SOL_SOCKET, SO_BUSY_POLL, &usec, sizeof(usec)) == 0;
        if (!busy_poll_enabled_) {
            throw std::runtime_error(
                "SO_BUSY_POLL failed (needs CAP_NET_ADMIN to go above net.core.busy_read)");
        }
    }
#else
    if (config.mode == SocketMode::KernelBusyPoll) {
        throw std::runtime_error("SO_BUSY_POLL is only available on Linux");
    }
#endif
}

int SocketSource::poll(Packet* packets, int max) {
    if (config_.mode == SocketMode::Blocking) {
        return receiveOne(packets);
    }
    return receiveMany(packets, max);
}

// One recvmsg() call, one packet.
int SocketSource::receiveOne(Packet* packets) {
    iovec vector {buffers_[0].data(), BUFFER_SIZE};

    msghdr header {};
    header.msg_iov = &vector;
    header.msg_iovlen = 1;
    header.msg_control = controls_[0].data();
    header.msg_controllen = CONTROL_SIZE;

    system_calls_++;
    long n = recvmsg(socket_.fd(), &header, 0);
    uint64_t now = readCounter();

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            empty_polls_++;
            return 0;
        }
        return -1;
    }

    packets[0].data = buffers_[0].data();
    packets[0].size = static_cast<std::size_t>(n);
    packets[0].rx_ticks = now;
    packets[0].kernel_ns = kernelTimestamp(header);
    return 1;
}

// recvmmsg(): many packets per system call (Linux). Elsewhere, falls back to
// one packet per call so the program still runs.
int SocketSource::receiveMany(Packet* packets, int max) {
#if defined(__linux__)
    int count = max < static_cast<int>(buffers_.size()) ? max : static_cast<int>(buffers_.size());

    mmsghdr messages[64];
    iovec vectors[64];
    if (count > 64) {
        count = 64;
    }

    for (int i = 0; i < count; ++i) {
        auto index = static_cast<std::size_t>(i);
        vectors[i].iov_base = buffers_[index].data();
        vectors[i].iov_len = BUFFER_SIZE;

        std::memset(&messages[i], 0, sizeof(mmsghdr));
        messages[i].msg_hdr.msg_iov = &vectors[i];
        messages[i].msg_hdr.msg_iovlen = 1;
        messages[i].msg_hdr.msg_control = controls_[index].data();
        messages[i].msg_hdr.msg_controllen = CONTROL_SIZE;
    }

    // MSG_WAITFORONE: block (up to the timeout) for the first packet only,
    // then take whatever else is already queued.
    int flags = config_.mode == SocketMode::BusyPoll ? MSG_DONTWAIT : MSG_WAITFORONE;

    system_calls_++;
    int n = recvmmsg(socket_.fd(), messages, static_cast<unsigned>(count), flags, nullptr);
    uint64_t now = readCounter();

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            empty_polls_++;
            return 0;
        }
        return -1;
    }

    for (int i = 0; i < n; ++i) {
        packets[i].data = buffers_[static_cast<std::size_t>(i)].data();
        packets[i].size = messages[i].msg_len;
        packets[i].rx_ticks = now;
        packets[i].kernel_ns = kernelTimestamp(messages[i].msg_hdr);
    }
    return n;
#else
    (void)max;
    return receiveOne(packets);
#endif
}

}  // namespace rx
