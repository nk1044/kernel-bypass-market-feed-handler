#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "common/itch_file_reader.h"
#include "common/udp_socket.h"
#include "fault_injector.h"
#include "history.h"
#include "moldudp/packet_builder.h"

struct RetransConfig {
    std::string bind_addr = "10.10.0.1";
    uint16_t port = 30002;            // 0 = pick any free port (tests)
    uint16_t max_per_request = 1000;  // requests for more are cut down to this
    uint64_t delay_us = 0;            // wait before replying (simulate a slow server)
    bool apply_faults = false;        // also fault the replies (tests receiver retries)
    FaultConfig faults;
    int core = -1;                    // pin the server thread (-1 = don't)
};

// Answers MoldUDP64 retransmission requests.
//
// Runs in its own thread with its own socket and its own PacketBuilder (never
// shared with the main thread). It reads messages straight from the mapped
// file using the History index, and sends normal downstream packets back to
// whoever asked (unicast).
class RetransServer {
public:
    RetransServer(const ItchFileReader& reader, const History& history,
                  const moldudp::Session& session, const RetransConfig& config);
    ~RetransServer();

    void start();
    void stop();  // asks the thread to finish, then joins it

    uint16_t port() const;  // the real port (useful when config.port was 0)

    // Statistics (safe to read from any thread)
    uint64_t requests() const { return requests_.load(std::memory_order_relaxed); }
    uint64_t rejected() const { return rejected_.load(std::memory_order_relaxed); }
    uint64_t messagesResent() const { return messages_resent_.load(std::memory_order_relaxed); }
    uint64_t packetsSent() const { return packets_sent_.load(std::memory_order_relaxed); }

private:
    void run();
    void answer(uint64_t sequence, uint16_t count, const sockaddr_in& to);
    void sendReply(const sockaddr_in& to);

    const ItchFileReader& reader_;
    const History& history_;
    moldudp::Session session_;
    RetransConfig config_;

    UdpSocket socket_;
    moldudp::PacketBuilder builder_;
    FaultInjector faults_;
    std::vector<SimPacket> fault_out_;

    std::thread thread_;
    std::atomic<bool> running_{false};

    std::atomic<uint64_t> requests_{0};
    std::atomic<uint64_t> rejected_{0};
    std::atomic<uint64_t> messages_resent_{0};
    std::atomic<uint64_t> packets_sent_{0};
};
