#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "itch/itch_parser.h"
#include "itch_builder.h"

using namespace itch;
namespace t = test_itch;

namespace {

// Remembers the last message of each kind, and how many times each method ran.
struct RecordingHandler : NullHandler {
    AddOrder add {};
    OrderExecuted executed {};
    OrderCancel cancel {};
    OrderDelete del {};
    OrderReplace replace {};
    SystemEvent event {};
    StockDirectory directory {};
    int calls = 0;

    void onAdd(const AddOrder& m) { add = m; ++calls; }
    void onExecute(const OrderExecuted& m) { executed = m; ++calls; }
    void onCancel(const OrderCancel& m) { cancel = m; ++calls; }
    void onDelete(const OrderDelete& m) { del = m; ++calls; }
    void onReplace(const OrderReplace& m) { replace = m; ++calls; }
    void onSystemEvent(const SystemEvent& m) { event = m; ++calls; }
    void onStockDirectory(const StockDirectory& m) { directory = m; ++calls; }
};

ParseStatus parse(const t::Bytes& msg, RecordingHandler& handler) {
    return parseMessage(msg.data(), static_cast<uint16_t>(msg.size()), handler);
}

}  // namespace

TEST(ItchParserTest, ParsesAddOrder) {
    RecordingHandler h;
    auto msg = t::addOrder(13, 4567, 'B', 100, 1824500, "AAPL", 34200000000000ULL);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.calls, 1);
    EXPECT_EQ(h.add.locate, 13);
    EXPECT_EQ(h.add.timestamp, 34200000000000ULL);
    EXPECT_EQ(h.add.order_ref, 4567u);
    EXPECT_EQ(h.add.side, 'B');
    EXPECT_EQ(h.add.shares, 100u);
    EXPECT_EQ(h.add.price, 1824500u);
    EXPECT_EQ(std::string(h.add.stock, 8), "AAPL    ");
}

TEST(ItchParserTest, ParsesAddOrderWithMpidAsAdd) {
    RecordingHandler h;
    auto msg = t::addOrderMpid(7, 99, 'S', 300, 500000);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.add.order_ref, 99u);
    EXPECT_EQ(h.add.side, 'S');
    EXPECT_EQ(h.add.shares, 300u);
    EXPECT_EQ(h.add.price, 500000u);
    EXPECT_EQ(std::string(h.add.stock, 8), "MSFT    ");
}

TEST(ItchParserTest, ParsesOrderExecuted) {
    RecordingHandler h;
    auto msg = t::orderExecuted(13, 4567, 40, 777);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.executed.order_ref, 4567u);
    EXPECT_EQ(h.executed.shares, 40u);
    EXPECT_EQ(h.executed.match, 777u);
    EXPECT_FALSE(h.executed.has_price);
}

TEST(ItchParserTest, ParsesOrderExecutedWithPrice) {
    RecordingHandler h;
    auto msg = t::orderExecutedWithPrice(13, 4567, 25, 1824600, 888);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.executed.order_ref, 4567u);
    EXPECT_EQ(h.executed.shares, 25u);
    EXPECT_EQ(h.executed.match, 888u);
    EXPECT_TRUE(h.executed.has_price);
    EXPECT_EQ(h.executed.price, 1824600u);
}

TEST(ItchParserTest, ParsesOrderCancel) {
    RecordingHandler h;
    auto msg = t::orderCancel(13, 4568, 50);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.cancel.locate, 13);
    EXPECT_EQ(h.cancel.order_ref, 4568u);
    EXPECT_EQ(h.cancel.shares, 50u);
}

TEST(ItchParserTest, ParsesOrderDelete) {
    RecordingHandler h;
    auto msg = t::orderDelete(13, 4567);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.del.order_ref, 4567u);
    EXPECT_EQ(h.del.timestamp, 4000u);
}

TEST(ItchParserTest, ParsesOrderReplace) {
    RecordingHandler h;
    auto msg = t::orderReplace(13, 4568, 4590, 150, 1824600);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.replace.old_order_ref, 4568u);
    EXPECT_EQ(h.replace.new_order_ref, 4590u);
    EXPECT_EQ(h.replace.shares, 150u);
    EXPECT_EQ(h.replace.price, 1824600u);
}

TEST(ItchParserTest, ParsesSystemEvent) {
    RecordingHandler h;
    auto msg = t::systemEvent(system_event::START_OF_MARKET_HOURS, 34200000000000ULL);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.event.event_code, 'Q');
    EXPECT_EQ(h.event.timestamp, 34200000000000ULL);
}

TEST(ItchParserTest, ParsesStockDirectory) {
    RecordingHandler h;
    auto msg = t::stockDirectory(13, "AAPL", 100);

    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.directory.locate, 13);
    EXPECT_EQ(std::string(h.directory.stock, 8), "AAPL    ");
    EXPECT_EQ(h.directory.round_lot_size, 100u);
}

TEST(ItchParserTest, ParsesRealStockDirectoryBytes) {
    // Second message of 12302019.NASDAQ_ITCH50 (also used in the MoldUDP64 tests).
    const t::Bytes msg = {
        0x52, 0x00, 0x01, 0x00, 0x00, 0x0a, 0x53, 0xa2, 0x88, 0x70, 0x58, 0x41, 0x20,
        0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x4e, 0x20, 0x00, 0x00, 0x00, 0x64, 0x4e,
        0x43, 0x5a, 0x20, 0x50, 0x4e, 0x20, 0x31, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x4e};

    RecordingHandler h;
    ASSERT_EQ(parse(msg, h), ParseStatus::Ok);
    EXPECT_EQ(h.directory.locate, 1);
    EXPECT_EQ(std::string(h.directory.stock, 8), "A       ");
    EXPECT_EQ(h.directory.round_lot_size, 100u);
}

TEST(ItchParserTest, SkipsKnownTypesWithoutCallingHandler) {
    RecordingHandler h;

    // 'P' trade, 'I' NOII and 'h' halt don't change the book.
    for (char type : {'P', 'Q', 'B', 'H', 'Y', 'L', 'V', 'W', 'K', 'J', 'h', 'I', 'N', 'O'}) {
        auto msg = t::header(type, 1, 1);
        EXPECT_EQ(parse(msg, h), ParseStatus::Ok) << "type " << type;
    }

    EXPECT_EQ(h.calls, 0);
}

TEST(ItchParserTest, RejectsUnknownType) {
    RecordingHandler h;
    t::Bytes msg(20, 0);
    msg[0] = 'Z';

    EXPECT_EQ(parse(msg, h), ParseStatus::UnknownType);
    EXPECT_EQ(h.calls, 0);
}

TEST(ItchParserTest, RejectsWrongLength) {
    RecordingHandler h;
    auto msg = t::addOrder(1, 1, 'B', 1, 1);
    msg.pop_back();  // 35 bytes instead of 36

    EXPECT_EQ(parse(msg, h), ParseStatus::BadLength);
    EXPECT_EQ(h.calls, 0);
}

TEST(ItchParserTest, RejectsEmptyMessage) {
    RecordingHandler h;
    uint8_t dummy = 0;

    EXPECT_EQ(parseMessage(&dummy, 0, h), ParseStatus::Empty);
}

TEST(ItchParserTest, ConvertsSymbolToCString) {
    char out[9];

    symbolToCString("AAPL    ", out);
    EXPECT_STREQ(out, "AAPL");

    symbolToCString("ABCDEFGH", out);
    EXPECT_STREQ(out, "ABCDEFGH");
}

TEST(ItchParserTest, LengthTableMatchesLayouts) {
    EXPECT_EQ(messageLength('A'), add_order::LENGTH);
    EXPECT_EQ(messageLength('F'), add_order_mpid::LENGTH);
    EXPECT_EQ(messageLength('E'), order_executed::LENGTH);
    EXPECT_EQ(messageLength('C'), order_executed_price::LENGTH);
    EXPECT_EQ(messageLength('X'), order_cancel::LENGTH);
    EXPECT_EQ(messageLength('D'), order_delete::LENGTH);
    EXPECT_EQ(messageLength('U'), order_replace::LENGTH);
    EXPECT_EQ(messageLength('S'), system_event::LENGTH);
    EXPECT_EQ(messageLength('R'), stock_directory::LENGTH);
    EXPECT_EQ(messageLength('?'), 0);
}
