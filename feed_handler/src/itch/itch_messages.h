#pragma once

#include <cstddef>
#include <cstdint>

// NASDAQ TotalView-ITCH 5.0 message layouts.
//
// Every offset is counted from the first byte of the message (the type byte),
// NOT from the 2-byte length prefix in front of it.
// The static_asserts check that each layout's last field ends exactly at the
// message length, so a typo in an offset fails at compile time.

namespace itch {

// ---------------------------------------------------------------------------
// Common header: the first 11 bytes of every message
// ---------------------------------------------------------------------------
constexpr std::size_t TYPE_OFFSET = 0;
constexpr std::size_t LOCATE_OFFSET = 1;      // 2 bytes, stock ID for the day
constexpr std::size_t TRACKING_OFFSET = 3;    // 2 bytes
constexpr std::size_t TIMESTAMP_OFFSET = 5;   // 6 bytes, ns since midnight
constexpr std::size_t HEADER_SIZE = 11;

static_assert(TIMESTAMP_OFFSET + 6 == HEADER_SIZE);

constexpr char SIDE_BUY = 'B';
constexpr char SIDE_SELL = 'S';

// Prices are Price(4): integer with 4 implied decimals. 1234500 = $123.45
constexpr uint32_t PRICE_SCALE = 10'000;

// ---------------------------------------------------------------------------
// Messages that change the order book
// ---------------------------------------------------------------------------

// 'A' Add Order
namespace add_order {
constexpr char TYPE = 'A';
constexpr std::size_t LENGTH = 36;
constexpr std::size_t ORDER_REF = 11;  // 8 bytes
constexpr std::size_t SIDE = 19;       // 1 byte, 'B' or 'S'
constexpr std::size_t SHARES = 20;     // 4 bytes
constexpr std::size_t STOCK = 24;      // 8 bytes, space padded
constexpr std::size_t PRICE = 32;      // 4 bytes
static_assert(PRICE + 4 == LENGTH);
}

// 'F' Add Order with MPID attribution: same as 'A' plus 4 bytes
namespace add_order_mpid {
constexpr char TYPE = 'F';
constexpr std::size_t LENGTH = 40;
constexpr std::size_t ATTRIBUTION = 36;  // 4 bytes
static_assert(ATTRIBUTION + 4 == LENGTH);
static_assert(add_order::LENGTH == ATTRIBUTION);
}

// 'E' Order Executed (at the order's own price)
namespace order_executed {
constexpr char TYPE = 'E';
constexpr std::size_t LENGTH = 31;
constexpr std::size_t ORDER_REF = 11;  // 8 bytes
constexpr std::size_t SHARES = 19;     // 4 bytes
constexpr std::size_t MATCH = 23;      // 8 bytes
static_assert(MATCH + 8 == LENGTH);
}

// 'C' Order Executed with Price (price may differ from the order's price)
namespace order_executed_price {
constexpr char TYPE = 'C';
constexpr std::size_t LENGTH = 36;
constexpr std::size_t ORDER_REF = 11;  // 8 bytes
constexpr std::size_t SHARES = 19;     // 4 bytes
constexpr std::size_t MATCH = 23;      // 8 bytes
constexpr std::size_t PRINTABLE = 31;  // 1 byte
constexpr std::size_t PRICE = 32;      // 4 bytes
static_assert(PRICE + 4 == LENGTH);
}

// 'X' Order Cancel (partial)
namespace order_cancel {
constexpr char TYPE = 'X';
constexpr std::size_t LENGTH = 23;
constexpr std::size_t ORDER_REF = 11;  // 8 bytes
constexpr std::size_t SHARES = 19;     // 4 bytes
static_assert(SHARES + 4 == LENGTH);
}

// 'D' Order Delete
namespace order_delete {
constexpr char TYPE = 'D';
constexpr std::size_t LENGTH = 19;
constexpr std::size_t ORDER_REF = 11;  // 8 bytes
static_assert(ORDER_REF + 8 == LENGTH);
}

// 'U' Order Replace: old order removed, new one added (new ref, same stock and side)
namespace order_replace {
constexpr char TYPE = 'U';
constexpr std::size_t LENGTH = 35;
constexpr std::size_t OLD_ORDER_REF = 11;  // 8 bytes
constexpr std::size_t NEW_ORDER_REF = 19;  // 8 bytes
constexpr std::size_t SHARES = 27;         // 4 bytes
constexpr std::size_t PRICE = 31;          // 4 bytes
static_assert(PRICE + 4 == LENGTH);
}

// ---------------------------------------------------------------------------
// Reference messages
// ---------------------------------------------------------------------------

// 'S' System Event
namespace system_event {
constexpr char TYPE = 'S';
constexpr std::size_t LENGTH = 12;
constexpr std::size_t EVENT_CODE = 11;  // 1 byte
static_assert(EVENT_CODE + 1 == LENGTH);

constexpr char START_OF_MESSAGES = 'O';
constexpr char START_OF_SYSTEM_HOURS = 'S';
constexpr char START_OF_MARKET_HOURS = 'Q';
constexpr char END_OF_MARKET_HOURS = 'M';
constexpr char END_OF_SYSTEM_HOURS = 'E';
constexpr char END_OF_MESSAGES = 'C';
}

// 'R' Stock Directory: maps stock locate -> symbol
namespace stock_directory {
constexpr char TYPE = 'R';
constexpr std::size_t LENGTH = 39;
constexpr std::size_t STOCK = 11;           // 8 bytes
constexpr std::size_t MARKET_CATEGORY = 19; // 1 byte
constexpr std::size_t ROUND_LOT_SIZE = 21;  // 4 bytes
constexpr std::size_t INVERSE = 38;         // 1 byte (last field)
static_assert(INVERSE + 1 == LENGTH);
}

// ---------------------------------------------------------------------------
// Lengths of every message type, including the ones we skip.
// Returns 0 for an unknown type.
// ---------------------------------------------------------------------------
constexpr uint16_t messageLength(char type) {
    switch (type) {
        case 'S': return 12;
        case 'R': return 39;
        case 'H': return 25;
        case 'Y': return 20;
        case 'L': return 26;
        case 'V': return 35;
        case 'W': return 12;
        case 'K': return 28;
        case 'J': return 35;
        case 'h': return 21;
        case 'A': return 36;
        case 'F': return 40;
        case 'E': return 31;
        case 'C': return 36;
        case 'X': return 23;
        case 'D': return 19;
        case 'U': return 35;
        case 'P': return 44;
        case 'Q': return 40;
        case 'B': return 19;
        case 'I': return 50;
        case 'N': return 20;
        case 'O': return 48;
        default:  return 0;
    }
}

}  // namespace itch
