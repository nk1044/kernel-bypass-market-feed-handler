#pragma once

// Test helper: builds ITCH 5.0 messages byte by byte, so tests can feed the
// parser and the books with hand-made input.

#include <cstdint>
#include <string>
#include <vector>

#include "itch/itch_messages.h"

namespace test_itch {

using Bytes = std::vector<uint8_t>;

// Writes `size` bytes of `value`, big-endian, at `offset`.
inline void putBE(Bytes& msg, std::size_t offset, uint64_t value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        msg[offset + size - 1 - i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

// Writes an 8-char symbol, padded with spaces.
inline void putStock(Bytes& msg, std::size_t offset, const std::string& stock) {
    for (std::size_t i = 0; i < 8; ++i) {
        msg[offset + i] = static_cast<uint8_t>(i < stock.size() ? stock[i] : ' ');
    }
}

// A zeroed message of the right length with the common header filled in.
inline Bytes header(char type, uint16_t locate, uint64_t timestamp, uint16_t tracking = 0) {
    Bytes msg(itch::messageLength(type), 0);
    msg[0] = static_cast<uint8_t>(type);
    putBE(msg, itch::LOCATE_OFFSET, locate, 2);
    putBE(msg, itch::TRACKING_OFFSET, tracking, 2);
    putBE(msg, itch::TIMESTAMP_OFFSET, timestamp, 6);
    return msg;
}

inline Bytes addOrder(uint16_t locate, uint64_t ref, char side, uint32_t shares,
                      uint32_t price, const std::string& stock = "AAPL",
                      uint64_t timestamp = 1000) {
    Bytes msg = header('A', locate, timestamp);
    putBE(msg, itch::add_order::ORDER_REF, ref, 8);
    msg[itch::add_order::SIDE] = static_cast<uint8_t>(side);
    putBE(msg, itch::add_order::SHARES, shares, 4);
    putStock(msg, itch::add_order::STOCK, stock);
    putBE(msg, itch::add_order::PRICE, price, 4);
    return msg;
}

inline Bytes addOrderMpid(uint16_t locate, uint64_t ref, char side, uint32_t shares,
                          uint32_t price, const std::string& mpid = "GSCO") {
    Bytes msg = header('F', locate, 1000);
    putBE(msg, itch::add_order::ORDER_REF, ref, 8);
    msg[itch::add_order::SIDE] = static_cast<uint8_t>(side);
    putBE(msg, itch::add_order::SHARES, shares, 4);
    putStock(msg, itch::add_order::STOCK, "MSFT");
    putBE(msg, itch::add_order::PRICE, price, 4);
    for (std::size_t i = 0; i < 4; ++i) {
        msg[itch::add_order_mpid::ATTRIBUTION + i] = static_cast<uint8_t>(mpid[i]);
    }
    return msg;
}

inline Bytes orderExecuted(uint16_t locate, uint64_t ref, uint32_t shares, uint64_t match = 1) {
    Bytes msg = header('E', locate, 2000);
    putBE(msg, itch::order_executed::ORDER_REF, ref, 8);
    putBE(msg, itch::order_executed::SHARES, shares, 4);
    putBE(msg, itch::order_executed::MATCH, match, 8);
    return msg;
}

inline Bytes orderExecutedWithPrice(uint16_t locate, uint64_t ref, uint32_t shares,
                                    uint32_t price, uint64_t match = 1) {
    Bytes msg = header('C', locate, 2000);
    putBE(msg, itch::order_executed_price::ORDER_REF, ref, 8);
    putBE(msg, itch::order_executed_price::SHARES, shares, 4);
    putBE(msg, itch::order_executed_price::MATCH, match, 8);
    msg[itch::order_executed_price::PRINTABLE] = 'Y';
    putBE(msg, itch::order_executed_price::PRICE, price, 4);
    return msg;
}

inline Bytes orderCancel(uint16_t locate, uint64_t ref, uint32_t shares) {
    Bytes msg = header('X', locate, 3000);
    putBE(msg, itch::order_cancel::ORDER_REF, ref, 8);
    putBE(msg, itch::order_cancel::SHARES, shares, 4);
    return msg;
}

inline Bytes orderDelete(uint16_t locate, uint64_t ref) {
    Bytes msg = header('D', locate, 4000);
    putBE(msg, itch::order_delete::ORDER_REF, ref, 8);
    return msg;
}

inline Bytes orderReplace(uint16_t locate, uint64_t old_ref, uint64_t new_ref,
                          uint32_t shares, uint32_t price) {
    Bytes msg = header('U', locate, 5000);
    putBE(msg, itch::order_replace::OLD_ORDER_REF, old_ref, 8);
    putBE(msg, itch::order_replace::NEW_ORDER_REF, new_ref, 8);
    putBE(msg, itch::order_replace::SHARES, shares, 4);
    putBE(msg, itch::order_replace::PRICE, price, 4);
    return msg;
}

inline Bytes systemEvent(char code, uint64_t timestamp = 100) {
    Bytes msg = header('S', 0, timestamp);
    msg[itch::system_event::EVENT_CODE] = static_cast<uint8_t>(code);
    return msg;
}

inline Bytes stockDirectory(uint16_t locate, const std::string& stock, uint32_t round_lot = 100) {
    Bytes msg = header('R', locate, 200);
    putStock(msg, itch::stock_directory::STOCK, stock);
    putBE(msg, itch::stock_directory::ROUND_LOT_SIZE, round_lot, 4);
    return msg;
}

}  // namespace test_itch
