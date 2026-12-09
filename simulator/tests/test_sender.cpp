// Sends to a unicast address on 127.0.0.1 and receives in the test, to check
// the bytes arrive unchanged. (Real multicast is tested by the integration
// script on the veth pair.)

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include <arpa/inet.h>

#include "common/udp_socket.h"
#include "sender.h"

namespace {

SenderConfig loopbackConfig(uint16_t port) {
    SenderConfig config;
    config.group = "127.0.0.1";
    config.port = port;
    config.interface_addr = "127.0.0.1";
    return config;
}

}  // namespace

TEST(SenderTest, SendsBytesUnchanged) {
    UdpSocket receiver;
    receiver.bind(makeAddress("127.0.0.1", 0));
    receiver.setReceiveTimeoutMs(1000);

    Sender sender(loopbackConfig(ntohs(receiver.localAddress().sin_port)));

    std::vector<uint8_t> packet = {9, 8, 7, 6, 5, 4, 3, 2, 1};
    ASSERT_TRUE(sender.send(packet.data(), packet.size()));

    uint8_t buffer[2048];
    long n = receiver.receiveFrom(buffer, sizeof(buffer), nullptr);
    ASSERT_EQ(n, static_cast<long>(packet.size()));
    EXPECT_EQ(std::vector<uint8_t>(buffer, buffer + n), packet);

    EXPECT_EQ(sender.packetsSent(), 1u);
    EXPECT_EQ(sender.bytesSent(), packet.size());
}

TEST(SenderTest, SendsBatchInOrder) {
    UdpSocket receiver;
    receiver.bind(makeAddress("127.0.0.1", 0));
    receiver.setReceiveTimeoutMs(1000);
    receiver.setReceiveBuffer(4 * 1024 * 1024);

    Sender sender(loopbackConfig(ntohs(receiver.localAddress().sin_port)));

    std::vector<SimPacket> packets(100);
    for (std::size_t i = 0; i < packets.size(); ++i) {
        uint8_t data[30];
        for (auto& b : data) {
            b = static_cast<uint8_t>(i);
        }
        packets[i].set(data, sizeof(data), i + 1, 1, false);
    }

    ASSERT_TRUE(sender.sendBatch(packets));
    EXPECT_EQ(sender.packetsSent(), 100u);

    for (std::size_t i = 0; i < packets.size(); ++i) {
        uint8_t buffer[2048];
        long n = receiver.receiveFrom(buffer, sizeof(buffer), nullptr);
        ASSERT_EQ(n, 30);
        EXPECT_EQ(buffer[0], static_cast<uint8_t>(i));
    }
}
