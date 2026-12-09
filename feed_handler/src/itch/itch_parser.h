#pragma once

#include <cstdint>
#include <cstring>

#include "common/byte_order.h"
#include "itch/itch_messages.h"

// ITCH 5.0 parser.
//
// parseMessage() reads the type byte, checks the length, reads the fields
// straight out of the buffer (no copy of the message, no allocation) and calls
// the matching method on a handler.
//
// The handler is a TEMPLATE parameter, not a virtual base class. The compiler
// knows the exact handler type, so it can inline the whole call. A handler only
// needs the methods it cares about if it inherits from itch::NullHandler.

namespace itch {

// ---------------------------------------------------------------------------
// Decoded fields, passed to the handler. Small plain structs; after inlining
// the compiler usually keeps them in registers.
// ---------------------------------------------------------------------------

struct AddOrder {
    uint16_t locate;
    uint64_t timestamp;
    uint64_t order_ref;
    char side;         // SIDE_BUY or SIDE_SELL
    uint32_t shares;
    uint32_t price;    // Price(4)
    const char* stock; // 8 chars, space padded, NOT null terminated
};

struct OrderExecuted {
    uint16_t locate;
    uint64_t timestamp;
    uint64_t order_ref;
    uint32_t shares;
    uint64_t match;
    bool has_price;    // true for 'C' messages
    uint32_t price;    // execution price, only valid if has_price
};

struct OrderCancel {
    uint16_t locate;
    uint64_t timestamp;
    uint64_t order_ref;
    uint32_t shares;
};

struct OrderDelete {
    uint16_t locate;
    uint64_t timestamp;
    uint64_t order_ref;
};

struct OrderReplace {
    uint16_t locate;
    uint64_t timestamp;
    uint64_t old_order_ref;
    uint64_t new_order_ref;
    uint32_t shares;
    uint32_t price;
};

struct SystemEvent {
    uint64_t timestamp;
    char event_code;
};

struct StockDirectory {
    uint16_t locate;
    uint64_t timestamp;
    const char* stock;  // 8 chars, space padded
    uint32_t round_lot_size;
};

// Inherit from this to get empty versions of every method,
// then write only the ones you need.
struct NullHandler {
    void onAdd(const AddOrder&) {}
    void onExecute(const OrderExecuted&) {}
    void onCancel(const OrderCancel&) {}
    void onDelete(const OrderDelete&) {}
    void onReplace(const OrderReplace&) {}
    void onSystemEvent(const SystemEvent&) {}
    void onStockDirectory(const StockDirectory&) {}
};

enum class ParseStatus {
    Ok,           // decoded (or a known type we skip)
    Empty,        // length 0
    UnknownType,  // type byte is not an ITCH 5.0 message
    BadLength     // length does not match the type's fixed length
};

// ---------------------------------------------------------------------------
// Small field readers. `msg` always points at the type byte.
// ---------------------------------------------------------------------------

inline uint16_t readLocate(const uint8_t* msg) {
    return read_be16(msg + LOCATE_OFFSET);
}

inline uint64_t readTimestamp(const uint8_t* msg) {
    return read_be48(msg + TIMESTAMP_OFFSET);
}

// ---------------------------------------------------------------------------
// The parser
// ---------------------------------------------------------------------------

template <typename Handler>
ParseStatus parseMessage(const uint8_t* msg, uint16_t length, Handler& handler) {
    if (length == 0) {
        return ParseStatus::Empty;
    }

    const char type = static_cast<char>(msg[TYPE_OFFSET]);
    const uint16_t expected = messageLength(type);

    if (expected == 0) {
        return ParseStatus::UnknownType;
    }

    if (length != expected) {
        return ParseStatus::BadLength;
    }

    // Cases are roughly in order of how often they appear in a real day.
    switch (type) {
        case add_order::TYPE:
        case add_order_mpid::TYPE: {
            // 'F' has the same first 36 bytes as 'A'; we ignore its MPID.
            AddOrder m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.order_ref = read_be64(msg + add_order::ORDER_REF);
            m.side = static_cast<char>(msg[add_order::SIDE]);
            m.shares = read_be32(msg + add_order::SHARES);
            m.price = read_be32(msg + add_order::PRICE);
            m.stock = reinterpret_cast<const char*>(msg + add_order::STOCK);
            handler.onAdd(m);
            break;
        }

        case order_delete::TYPE: {
            OrderDelete m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.order_ref = read_be64(msg + order_delete::ORDER_REF);
            handler.onDelete(m);
            break;
        }

        case order_replace::TYPE: {
            OrderReplace m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.old_order_ref = read_be64(msg + order_replace::OLD_ORDER_REF);
            m.new_order_ref = read_be64(msg + order_replace::NEW_ORDER_REF);
            m.shares = read_be32(msg + order_replace::SHARES);
            m.price = read_be32(msg + order_replace::PRICE);
            handler.onReplace(m);
            break;
        }

        case order_executed::TYPE: {
            OrderExecuted m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.order_ref = read_be64(msg + order_executed::ORDER_REF);
            m.shares = read_be32(msg + order_executed::SHARES);
            m.match = read_be64(msg + order_executed::MATCH);
            m.has_price = false;
            m.price = 0;
            handler.onExecute(m);
            break;
        }

        case order_cancel::TYPE: {
            OrderCancel m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.order_ref = read_be64(msg + order_cancel::ORDER_REF);
            m.shares = read_be32(msg + order_cancel::SHARES);
            handler.onCancel(m);
            break;
        }

        case order_executed_price::TYPE: {
            OrderExecuted m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.order_ref = read_be64(msg + order_executed_price::ORDER_REF);
            m.shares = read_be32(msg + order_executed_price::SHARES);
            m.match = read_be64(msg + order_executed_price::MATCH);
            m.has_price = true;
            m.price = read_be32(msg + order_executed_price::PRICE);
            handler.onExecute(m);
            break;
        }

        case stock_directory::TYPE: {
            StockDirectory m;
            m.locate = readLocate(msg);
            m.timestamp = readTimestamp(msg);
            m.stock = reinterpret_cast<const char*>(msg + stock_directory::STOCK);
            m.round_lot_size = read_be32(msg + stock_directory::ROUND_LOT_SIZE);
            handler.onStockDirectory(m);
            break;
        }

        case system_event::TYPE: {
            SystemEvent m;
            m.timestamp = readTimestamp(msg);
            m.event_code = static_cast<char>(msg[system_event::EVENT_CODE]);
            handler.onSystemEvent(m);
            break;
        }

        default:
            // Known type that does not affect the book (P, Q, B, H, I, ...).
            break;
    }

    return ParseStatus::Ok;
}

// Copies an 8-byte space-padded ITCH symbol into a normal string without
// the trailing spaces. For printing only; never on the hot path.
inline void symbolToCString(const char* stock, char out[9]) {
    std::memcpy(out, stock, 8);
    int end = 8;
    while (end > 0 && out[end - 1] == ' ') {
        --end;
    }
    out[end] = '\0';
}

}  // namespace itch
