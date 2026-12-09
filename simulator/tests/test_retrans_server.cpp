// Runs the retransmission server on 127.0.0.1 with a history built from a
// synthetic file, sends requests from the test and checks the replies are
// byte-identical to the file.

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "common/itch_file_reader.h"
#include "common/udp_socket.h"
#include "history.h"
#include "moldudp/moldudp64.h"
#include "moldudp/request.h"
#include "packer.h"
#include "retrans_server.h"
#include "synthetic_file.h"

using namespace moldudp;

namespace {

const Session kSession = makeSession("RETRANS");

class RetransServerTest : public ::testing::Test {
protected:
    SyntheticFile file{5000};
    ItchFileReader reader{file.path()};
    History history{reader};
    std::unique_ptr<RetransServer> server;
    UdpSocket client;

    void SetUp() override {
        // Publish the whole file, like the simulator does while sending.
        Packer packer(reader, kSession, PackerConfig{}, &history);
        PacketBuilder builder;
        PacketInfo info;
        while (packer.next(builder, info)) {
            history.publish(info.first_sequence + info.count - 1);
        }

        RetransConfig config;
        config.bind_addr = "127.0.0.1";
        config.port = 0;
        config.max_per_request = 1000;
        server = std::make_unique<RetransServer>(reader, history, kSession, config);
        server->start();

        client.bind(makeAddress("127.0.0.1", 0));
        client.setReceiveTimeoutMs(300);
    }

    void request(uint64_t sequence, uint16_t count, const Session& session = kSession) {
        Request r;
        r.session = session;
        r.sequence = sequence;
        r.count = count;

        uint8_t bytes[REQUEST_SIZE];
        encodeRequest(r, bytes);
        client.sendTo(bytes, REQUEST_SIZE, makeAddress("127.0.0.1", server->port()));
    }

    // Receives reply packets until the timeout; returns (sequence, message) pairs.
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> receiveAll() {
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> messages;
        uint8_t buffer[2048];

        while (true) {
            long n = client.receiveFrom(buffer, sizeof(buffer), nullptr);
            if (n <= 0) {
                break;
            }

            PacketView view;
            EXPECT_EQ(decodePacket(buffer, static_cast<std::size_t>(n), view), DecodeStatus::Ok);

            uint64_t seq = view.sequence;
            std::size_t offset = 0;
            MessageView msg;
            while (view.next(offset, msg)) {
                messages.emplace_back(seq++, std::vector<uint8_t>(msg.data, msg.data + msg.length));
            }
        }
        return messages;
    }
};

}  // namespace

TEST_F(RetransServerTest, ResendsRequestedRangeExactly) {
    request(100, 50);
    auto got = receiveAll();

    ASSERT_EQ(got.size(), 50u);
    for (std::size_t i = 0; i < got.size(); ++i) {
        EXPECT_EQ(got[i].first, 100 + i);
        EXPECT_EQ(got[i].second, file.message(100 + i).bytes);
    }
    EXPECT_EQ(server->messagesResent(), 50u);
}

TEST_F(RetransServerTest, RangeAcrossManyPackets) {
    request(1, 900);
    auto got = receiveAll();

    ASSERT_EQ(got.size(), 900u);
    for (std::size_t i = 0; i < got.size(); ++i) {
        ASSERT_EQ(got[i].first, 1 + i);
        ASSERT_EQ(got[i].second, file.message(1 + i).bytes);
    }
    EXPECT_GT(server->packetsSent(), 1u);
}

TEST_F(RetransServerTest, ClampsToMaxPerRequest) {
    request(1, 3000);
    EXPECT_EQ(receiveAll().size(), 1000u);
}

TEST_F(RetransServerTest, ClampsToHighestPublished) {
    request(4990, 100);
    auto got = receiveAll();

    ASSERT_EQ(got.size(), 11u);  // 4990..5000
    EXPECT_EQ(got.back().first, 5000u);
}

TEST_F(RetransServerTest, IgnoresSequenceBeyondPublished) {
    request(6000, 10);
    EXPECT_TRUE(receiveAll().empty());
    EXPECT_EQ(server->rejected(), 1u);
}

TEST_F(RetransServerTest, IgnoresWrongSession) {
    request(1, 10, makeSession("OTHER"));
    EXPECT_TRUE(receiveAll().empty());
    EXPECT_EQ(server->rejected(), 1u);
}

TEST_F(RetransServerTest, IgnoresBadRequestSize) {
    uint8_t junk[7] = {};
    client.sendTo(junk, sizeof(junk), makeAddress("127.0.0.1", server->port()));

    EXPECT_TRUE(receiveAll().empty());
    EXPECT_EQ(server->rejected(), 1u);
}
