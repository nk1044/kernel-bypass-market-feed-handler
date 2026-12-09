#pragma once

#include <cstddef>
#include <cstdint>
#include <ostream>
#include <vector>

#include "book/book_types.h"

namespace book {

// Writes the top `depth` levels of every non-empty stock as plain text:
//
//   <locate> B <level> <price> <shares>
//   <locate> S <level> <price> <shares>
//
// Any two runs (file replay, network, reference book, fast book) can then be
// compared with `diff`. Works with any book that has topLevels().
template <typename Book>
void writeSnapshot(const Book& book, std::ostream& out, std::size_t depth) {
    std::vector<Level> levels;

    for (std::size_t locate = 0; locate < MAX_STOCKS; ++locate) {
        auto id = static_cast<uint16_t>(locate);

        for (Side side : {Side::Buy, Side::Sell}) {
            book.topLevels(id, side, depth, levels);

            for (std::size_t i = 0; i < levels.size(); ++i) {
                out << locate << ' ' << (side == Side::Buy ? 'B' : 'S') << ' '
                    << i << ' ' << levels[i].price << ' ' << levels[i].shares << '\n';
            }
        }
    }
}

// True if the top `depth` levels of both sides of one stock are identical.
template <typename BookA, typename BookB>
bool sameTopLevels(const BookA& a, const BookB& b, uint16_t locate, std::size_t depth,
                   std::vector<Level>& scratch_a, std::vector<Level>& scratch_b) {
    for (Side side : {Side::Buy, Side::Sell}) {
        a.topLevels(locate, side, depth, scratch_a);
        b.topLevels(locate, side, depth, scratch_b);
        if (scratch_a != scratch_b) {
            return false;
        }
    }
    return true;
}

}  // namespace book
