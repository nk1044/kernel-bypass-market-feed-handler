#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/udp_socket.h"
#include "moldudp/moldudp64.h"
#include "recv/packet_source.h"

namespace rx {

// The four standard-socket receive paths.
enum class SocketMode {
    Blocking,        // recvmsg; the thread sleeps until a packet arrives
    Recvmmsg,        // recvmmsg; up to `batch` packets per system call
    BusyPoll,        // non-blocking recvmmsg in a spin loop; the thread never sleeps
    KernelBusyPoll   // blocking + SO_BUSY_POLL: the kernel polls the NIC queue for us
};

const char* socketModeName(SocketMode mode);

struct SocketSourceConfig {
    std::string group = "239.1.1.1";
    uint16_t port = 30001;
    std::string interface_addr = "10.10.0.2";
    SocketMode mode = SocketMode::Blocking;
    int batch = 32;                     // packets per recvmmsg call
    int receive_buffer = 64 * 1024 * 1024;
    int busy_poll_us = 50;              // SO_BUSY_POLL time (KernelBusyPoll only)
    bool kernel_timestamps = true;      // ask for SO_TIMESTAMPNS (Linux)
    int timeout_ms = 100;               // blocking modes: wake up this often to check for stop
};

// Receives the multicast feed through a normal UDP socket.
// Satisfies the PacketSource concept.
class SocketSource {
public:
    explicit SocketSource(const SocketSourceConfig& config);

    // Fills up to `max` packets. Returns how many (0 on timeout / nothing
    // waiting), or -1 on a real error.
    int poll(Packet* packets, int max);

    // Socket buffers are reused on the next poll(); nothing to do here.
    void release() {}

    int actualReceiveBuffer() const { return actual_receive_buffer_; }
    uint64_t systemCalls() const { return system_calls_; }
    uint64_t emptyPolls() const { return empty_polls_; }
    bool busyPollEnabled() const { return busy_poll_enabled_; }
    SocketMode mode() const { return config_.mode; }

private:
    int receiveOne(Packet* packets);
    int receiveMany(Packet* packets, int max);

    SocketSourceConfig config_;
    UdpSocket socket_;
    int actual_receive_buffer_ = 0;
    bool busy_poll_enabled_ = false;

    // One receive buffer (+ space for the kernel timestamp) per batch slot.
    static constexpr std::size_t BUFFER_SIZE = 2048;
    static constexpr std::size_t CONTROL_SIZE = 64;
    std::vector<std::array<uint8_t, BUFFER_SIZE>> buffers_;
    std::vector<std::array<uint8_t, CONTROL_SIZE>> controls_;

    uint64_t system_calls_ = 0;
    uint64_t empty_polls_ = 0;
};

static_assert(PacketSource<SocketSource>);

}  // namespace rx
