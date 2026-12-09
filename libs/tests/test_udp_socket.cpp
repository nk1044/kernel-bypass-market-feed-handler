// Socket tests use only the loopback interface (127.0.0.1), so they run
// anywhere without root or special network set-up.

#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <arpa/inet.h>

#include "common/udp_socket.h"

TEST(UdpSocketTest, MakesAddress) {
    sockaddr_in address = makeAddress("10.10.0.1", 30001);

    EXPECT_EQ(address.sin_family, AF_INET);
    EXPECT_EQ(ntohs(address.sin_port), 30001);
    EXPECT_EQ(addressToString(address), "10.10.0.1:30001");
}

TEST(UdpSocketTest, RejectsBadAddress) {
    EXPECT_THROW(makeAddress("not-an-ip", 1), std::invalid_argument);
    EXPECT_THROW(makeAddress("300.1.1.1", 1), std::invalid_argument);
}

TEST(UdpSocketTest, SendsAndReceivesOnLoopback) {
    UdpSocket receiver;
    receiver.bind(makeAddress("127.0.0.1", 0));  // port 0 = any free port
    receiver.setReceiveTimeoutMs(1000);
    sockaddr_in to = receiver.localAddress();

    UdpSocket sender;
    std::vector<uint8_t> payload = {1, 2, 3, 4, 5};
    ASSERT_EQ(sender.sendTo(payload.data(), payload.size(), to), 5);

    uint8_t buffer[64];
    sockaddr_in from {};
    long n = receiver.receiveFrom(buffer, sizeof(buffer), &from);

    ASSERT_EQ(n, 5);
    EXPECT_EQ(std::vector<uint8_t>(buffer, buffer + n), payload);
    EXPECT_EQ(from.sin_addr.s_addr, htonl(INADDR_LOOPBACK));
}

TEST(UdpSocketTest, ReceiveTimesOut) {
    UdpSocket receiver;
    receiver.bind(makeAddress("127.0.0.1", 0));
    receiver.setReceiveTimeoutMs(50);

    uint8_t buffer[16];
    EXPECT_EQ(receiver.receiveFrom(buffer, sizeof(buffer), nullptr), -1);
    EXPECT_TRUE(errno == EAGAIN || errno == EWOULDBLOCK);
}

TEST(UdpSocketTest, NonBlockingReturnsImmediately) {
    UdpSocket receiver;
    receiver.bind(makeAddress("127.0.0.1", 0));
    receiver.setNonBlocking();

    uint8_t buffer[16];
    EXPECT_EQ(receiver.receiveFrom(buffer, sizeof(buffer), nullptr), -1);
    EXPECT_TRUE(errno == EAGAIN || errno == EWOULDBLOCK);
}

TEST(UdpSocketTest, BufferSizesAreApplied) {
    UdpSocket socket;
    EXPECT_GT(socket.setReceiveBuffer(1 << 20), 0);
    EXPECT_GT(socket.setSendBuffer(1 << 20), 0);
}

TEST(UdpSocketTest, MovedSocketKeepsDescriptor) {
    UdpSocket a;
    int fd = a.fd();
    UdpSocket b(std::move(a));

    EXPECT_EQ(b.fd(), fd);
    EXPECT_EQ(a.fd(), -1);
}

TEST(UdpSocketTest, MulticastSendOptionsWork) {
    UdpSocket socket;
    EXPECT_NO_THROW(socket.setMulticastInterface("127.0.0.1"));
    EXPECT_NO_THROW(socket.setMulticastTtl(1));
    EXPECT_NO_THROW(socket.setMulticastLoop(false));
}
