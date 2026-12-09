#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "common/byte_order.h"
#include "moldudp/request.h"

using namespace moldudp;

TEST(RequestTest, EncodesFieldsAtSpecOffsets) {
    Request request;
    request.session = makeSession("20191230");
    request.sequence = 0x0102030405060708ULL;
    request.count = 500;

    uint8_t bytes[REQUEST_SIZE];
    encodeRequest(request, bytes);

    EXPECT_EQ(std::string(reinterpret_cast<char*>(bytes), 10), "20191230  ");
    EXPECT_EQ(read_be64(bytes + 10), 0x0102030405060708ULL);
    EXPECT_EQ(read_be16(bytes + 18), 500);
}

TEST(RequestTest, RoundTrips) {
    Request in;
    in.session = makeSession("SESSION01");
    in.sequence = 123456789;
    in.count = 65535;

    uint8_t bytes[REQUEST_SIZE];
    encodeRequest(in, bytes);

    Request out;
    ASSERT_TRUE(decodeRequest(bytes, REQUEST_SIZE, out));
    EXPECT_EQ(out.session, in.session);
    EXPECT_EQ(out.sequence, in.sequence);
    EXPECT_EQ(out.count, in.count);
}

TEST(RequestTest, RejectsWrongSize) {
    uint8_t bytes[REQUEST_SIZE + 1] = {};
    Request out;

    EXPECT_FALSE(decodeRequest(bytes, REQUEST_SIZE - 1, out));
    EXPECT_FALSE(decodeRequest(bytes, REQUEST_SIZE + 1, out));
    EXPECT_FALSE(decodeRequest(nullptr, REQUEST_SIZE, out));
    EXPECT_TRUE(decodeRequest(bytes, REQUEST_SIZE, out));
}
