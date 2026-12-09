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

## Simulator

**Packet history: checkpoint every 64th message.**
Options: one entry per packet (design doc), one per message, sparse checkpoints.
Chosen: checkpoints. Sequence N is always the Nth file message, so an offset every 64
messages finds any message in at most 63 steps. It needs ~35 MB for a full day, does not
depend on how packets are packed, and is preallocated, so the retransmission thread can
read it while the main thread writes (release/acquire on the highest published sequence).

**PRNG: xorshift64*, four draws per data packet.**
Fast, and a fixed number of draws keeps runs with the same seed identical.

**Send times: monotonic ns per data packet, binary file.**
Same clock as the feed handler's book-done samples, so `wire_latency` can subtract them
directly. Both programs must run on the same machine.

## Feed handler

**One pipeline, templated on a `PacketSource` concept.**
Every receive path implements `poll()` + `release()`. The decode/gate/parse/book code is
shared, so a comparison between paths measures only the receive path.

**Sequence gate copies buffered packets.**
Required for AF_XDP: holding UMEM frames would starve the Fill ring. The copy only happens
when there is a gap, never on the fast path.

**Retransmission socket polled only while recovering.**
Replies can only arrive after a request. Checking that socket on every loop pass would add
a system call to the fast path.

**Give up = skip and mark stale.**
When retries run out or the reorder buffer is full, the gate skips the hole, marks the
books STALE (reported at the end, and with any snapshot) and keeps going. A production
system would also resynchronise from a snapshot feed. That is out of scope here.

**Model B ring carries message copies (≤ 50 bytes each), not packet pointers.**
It is simple, safe with AF_XDP frame recycling, and one item is about one cache line.

**Namespace `rx`, not `recv`.**
`recv` clashes with the POSIX `recv()` function.

**AF_XDP: load our own program, inhibit libxdp's default one.**
Our program matches only the feed's group and port and passes everything else to the
kernel. That includes the unicast retransmission replies, which the normal UDP socket
receives.
