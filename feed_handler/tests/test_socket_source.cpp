// Receives real multicast packets on the loopback interface (sender and
// receiver on this host, multicast loop on), for each socket mode that
// works on every OS.

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "common/udp_socket.h"
#include "recv/socket_source.h"

using namespace rx;

namespace {

constexpr const char* GROUP = "239.1.1.77";
constexpr uint16_t PORT = 39077;

void sendPackets(int count) {
    UdpSocket sender;
    sender.setMulticastInterface("127.0.0.1");
    sender.setMulticastLoop(true);
    sender.setMulticastTtl(0);

    for (int i = 0; i < count; ++i) {
        uint8_t payload[3] = {static_cast<uint8_t>(i), 0xAB, 0xCD};
        sender.sendTo(payload, sizeof(payload), makeAddress(GROUP, PORT));
    }
}

SocketSourceConfig loopbackConfig(SocketMode mode) {
    SocketSourceConfig config;
    config.group = GROUP;
    config.port = PORT;
    config.interface_addr = "127.0.0.1";
    config.mode = mode;
    config.receive_buffer = 1 << 20;
    config.timeout_ms = 200;
    return config;
}

// Polls until `count` packets arrived or polling stops producing anything.
std::vector<std::vector<uint8_t>> receive(SocketSource& source, std::size_t count) {
    std::vector<std::vector<uint8_t>> got;
    Packet packets[32];
    int idle = 0;

    while (got.size() < count && idle < 200000) {
        int n = source.poll(packets, 32);
        if (n <= 0) {
            ++idle;
            continue;
        }
        for (int i = 0; i < n; ++i) {
            got.emplace_back(packets[i].data, packets[i].data + packets[i].size);
            EXPECT_NE(packets[i].rx_ticks, 0u);
        }
        source.release();
    }
    return got;
}

}  // namespace

TEST(SocketSourceTest, BlockingReceivesMulticast) {
    SocketSource source(loopbackConfig(SocketMode::Blocking));
    sendPackets(10);

    auto got = receive(source, 10);
    ASSERT_EQ(got.size(), 10u);
    for (std::size_t i = 0; i < got.size(); ++i) {
        EXPECT_EQ(got[i], (std::vector<uint8_t>{static_cast<uint8_t>(i), 0xAB, 0xCD}));
    }
}

TEST(SocketSourceTest, BatchModeReceivesMulticast) {
    SocketSource source(loopbackConfig(SocketMode::Recvmmsg));
    sendPackets(50);

    EXPECT_EQ(receive(source, 50).size(), 50u);
}

TEST(SocketSourceTest, BusyPollReturnsZeroWhenIdle) {
    SocketSource source(loopbackConfig(SocketMode::BusyPoll));
    Packet packets[4];

    EXPECT_EQ(source.poll(packets, 4), 0);
    EXPECT_GE(source.emptyPolls(), 1u);

    sendPackets(5);
    EXPECT_EQ(receive(source, 5).size(), 5u);
}

TEST(SocketSourceTest, BlockingTimesOutWithNoTraffic) {
    SocketSource source(loopbackConfig(SocketMode::Blocking));
    Packet packets[1];

    EXPECT_EQ(source.poll(packets, 1), 0);
}
