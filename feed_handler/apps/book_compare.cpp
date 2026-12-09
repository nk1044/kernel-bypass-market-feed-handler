// book_compare: proves the fast book is correct.
//
// Every message from the file goes to BOTH the reference book and the fast
// book. After each message that changes a book, the top levels of that stock
// are compared. The program stops at the first difference and prints it.
//
// Usage: ./book_compare <itch file> [--limit N] [--depth D]

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "book/fast_book.h"
#include "book/reference_book.h"
#include "book/snapshot.h"
#include "common/clock.h"
#include "common/itch_file_reader.h"
#include "itch/itch_parser.h"

using namespace std;

// Forwards every message to both books and remembers which stock it touched.
struct CompareHandler {
    book::ReferenceBook& reference;
    book::FastBook& fast;
    uint16_t last_locate = 0;
    bool book_changed = false;

    void onAdd(const itch::AddOrder& m) {
        reference.onAdd(m);
        fast.onAdd(m);
        touched(m.locate);
    }

    void onExecute(const itch::OrderExecuted& m) {
        reference.onExecute(m);
        fast.onExecute(m);
        touched(m.locate);
    }

    void onCancel(const itch::OrderCancel& m) {
        reference.onCancel(m);
        fast.onCancel(m);
        touched(m.locate);
    }

    void onDelete(const itch::OrderDelete& m) {
        reference.onDelete(m);
        fast.onDelete(m);
        touched(m.locate);
    }

    void onReplace(const itch::OrderReplace& m) {
        reference.onReplace(m);
        fast.onReplace(m);
        touched(m.locate);
    }

    void onStockDirectory(const itch::StockDirectory& m) {
        reference.onStockDirectory(m);
        fast.onStockDirectory(m);
    }

    void onSystemEvent(const itch::SystemEvent&) {}

    void touched(uint16_t locate) {
        last_locate = locate;
        book_changed = true;
    }
};

void printLevels(const char* name, const vector<book::Level>& levels) {
    cout << "  " << name << ":";
    for (const auto& level : levels) {
        cout << ' ' << level.price << 'x' << level.shares;
    }
    cout << '\n';
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cerr << "Usage: ./book_compare <itch file> [--limit N] [--depth D]" << endl;
        return 1;
    }

    string path = argv[1];
    uint64_t limit = UINT64_MAX;
    size_t depth = 5;

    for (int i = 2; i < argc; ++i) {
        string arg = argv[i];
        if (arg == "--limit" && i + 1 < argc) {
            limit = stoull(argv[++i]);
        } else if (arg == "--depth" && i + 1 < argc) {
            depth = stoul(argv[++i]);
        } else {
            cerr << "Unknown option: " << arg << endl;
            return 1;
        }
    }

    try {
        ItchFileReader reader(path);

        book::ReferenceBook reference;
        book::FastBook fast(book::FastBook::DEFAULT_MAX_ORDERS);
        CompareHandler handler{reference, fast};

        vector<book::Level> a;
        vector<book::Level> b;

        uint64_t offset = 0;
        uint64_t count = 0;
        uint64_t compared = 0;
        size_t peak_orders = 0;
        uint64_t start_ns = monotonicNs();

        while (offset < reader.size() && count < limit) {
            const uint8_t* msg = nullptr;
            uint16_t len = 0;
            string error;

            if (!reader.readMessage(offset, msg, len, error)) {
                cerr << "ERROR: " << error << endl;
                return 1;
            }

            handler.book_changed = false;
            itch::parseMessage(msg, len, handler);
            offset += 2 + len;
            count++;

            if (!handler.book_changed) {
                continue;
            }

            compared++;
            if (fast.liveOrders() > peak_orders) {
                peak_orders = fast.liveOrders();
            }

            bool same = book::sameTopLevels(reference, fast, handler.last_locate, depth, a, b)
                        && reference.liveOrders() == fast.liveOrders();

            if (!same) {
                cout << "MISMATCH at message " << count << " (type "
                     << static_cast<char>(msg[0]) << ", locate " << handler.last_locate << ")\n";
                for (book::Side side : {book::Side::Buy, book::Side::Sell}) {
                    const char* name = side == book::Side::Buy ? "bids" : "asks";
                    cout << name << '\n';
                    reference.topLevels(handler.last_locate, side, depth, a);
                    fast.topLevels(handler.last_locate, side, depth, b);
                    printLevels("reference", a);
                    printLevels("fast     ", b);
                }
                cout << "live orders: reference " << reference.liveOrders()
                     << ", fast " << fast.liveOrders() << '\n';
                return 1;
            }
        }

        double seconds = static_cast<double>(monotonicNs() - start_ns) / 1e9;

        cout << "MATCH: " << count << " messages, " << compared
             << " book updates compared at depth " << depth << '\n';
        cout << "time: " << seconds << " s\n";
        cout << "peak live orders: " << peak_orders << '\n';
        cout << "live orders at end: " << fast.liveOrders() << '\n';
        cout << "unknown orders: reference " << reference.stats().unknown_order
             << ", fast " << fast.stats().unknown_order << '\n';
        cout << "pool full events: " << fast.poolFull() << '\n';
        cout << "level vector growths: " << fast.levelGrowths() << '\n';
        return 0;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
