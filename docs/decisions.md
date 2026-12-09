# Design Decisions

Every non-obvious choice: the options, what was chosen, and why.

## Parser

**Handler as a template parameter, not a virtual interface.**
Options: virtual base class, `std::function`, template parameter.
Chosen: template parameter. The compiler sees the concrete handler type, so it can inline
the book update into the parser's `switch`. There is no indirect call per message.

**Small field structs passed to the handler.**
Options: pass the raw pointer and let the handler read fields, or decode into small
structs. Chosen: small structs (`AddOrder`, `OrderDelete`, ...). They are easier to read and
test, and after inlining they live in registers, so they cost nothing.

**Big-endian reads with a byte loop (`read_be<N>`).**
The compiler turns the loop into a load plus a byte swap. It never casts the buffer to an
integer pointer, which would be undefined behaviour (alignment and strict aliasing).

## Order book

**Two books: reference and fast.**
The reference book uses standard containers and is never optimised. The fast book is
checked against it after every update (`book_compare`). Every optimisation can be
verified the same way.

**Order storage: pool of 12-byte slots with 32-bit indices.**
Peak live orders on a real day are 1.92 M, so the default pool is 4 M slots (48 MB).
32-bit indices instead of pointers keep the map entries and order slots small.

**Order lookup: open addressing with linear probing.**
Options: `std::unordered_map`, open addressing, Robin Hood hashing.
Chosen: linear probing with backward-shift deletion and Fibonacci hashing. It is one flat
array, it needs no tombstones, and it is simple enough to read in one sitting.
Map capacity = 2 × pool size (8 M entries, about 23% full at the real peak). Halving it was
measured to be slower (see `optimisation-log.md`).

**Price levels: sorted vector per side, best level at the back.**
Options: array indexed by price tick, `std::map`, sorted vector.
Measured: prices span 0.0001 to 199,999.99, and one stock reached 4,227 levels on one side.
A tick-indexed array cannot cover that range. A sorted vector keeps levels contiguous, and
almost all updates happen near the best price, which is at the back, so inserts and erases
move very few elements. Lookups check the best level first, then binary-search.

**Levels reserved per stock on the Stock Directory (`R`) message.**
`R` messages arrive before trading starts, so reserving 64 levels per side at that point
happens outside the hot path.

## Common

**Timer: CPU counter, converted to ns after the run.**
`rdtsc` on x86_64, `cntvct_el0` on arm64, behind `libs/common/arch/cpu.h`. Reading the
counter costs a few ns, compared with ~15–50 ns for `clock_gettime`.

**Latency recorder: preallocated array, sort afterwards.**
`record()` is one store and one increment. Percentiles use the nearest-rank method.
`sample_every` caps memory on full-day runs.
