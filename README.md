# Kernel-Bypass Market Data Feed Handler

A low-latency market data feed handler in C++20. It receives **NASDAQ TotalView-ITCH 5.0**
over **MoldUDP64 multicast**, recovers lost packets through retransmission, and maintains a
live order book for every stock.

The same decode → recovery → parse → book pipeline runs behind **five Linux receive paths**,
so their latency can be compared on identical code:

| Path | How packets reach the program |
|------|-------------------------------|
| `blocking` | `recvmsg`; the thread sleeps until a packet arrives |
| `recvmmsg` | many packets per system call |
| `busypoll` | non-blocking socket read in a spin loop on an isolated core |
| `kbusypoll` | kernel busy polling (`SO_BUSY_POLL`) inside the read call |
| `xdp` | **AF_XDP kernel bypass**: an XDP/eBPF program redirects feed frames into user-space memory, skipping the kernel network stack |

## Results

### Wire-to-book latency by receive path

Time from the exchange simulator's `send()` to the order book being updated, for every
message of the **09:30 market open** (09:30:00–09:31:00, 2.42 M messages in 1.49 M packets),
replayed at real speed from a real NASDAQ day (2019-12-30). Median run of 3 per
configuration.

| Receive path | Threads | p50 | p99 | p99.9 | Max |
|--------------|---------|-----|-----|-------|-----|
| **AF_XDP** | 1 | **3.8 µs** | **3.4 ms** | **6.8 ms** | 11.6 ms |
| Busy-poll socket | 1 | 4.7 µs | 4.0 ms | 21.5 ms | 25.5 ms |
| Busy-poll socket | 2 | 6.9 µs | 9.2 ms | 14.9 ms | 31.7 ms |
| AF_XDP | 2 | 7.2 µs | 10.2 ms | 19.9 ms | 64.1 ms |
| `recvmmsg` | 1 | 995 µs | 8.2 ms | 17.1 ms | 37.8 ms |
| Blocking `recvmsg` | 1 | 1,035 µs | 8.9 ms | 19.0 ms | 37.7 ms |
| `SO_BUSY_POLL` | 1 | 1,129 µs | 8.3 ms | 21.7 ms | 46.7 ms |
| `SO_BUSY_POLL` | 2 | 1,500 µs | 13.5 ms | 22.0 ms | 70.7 ms |
| `recvmmsg` | 2 | 1,626 µs | 14.3 ms | 18.5 ms | 25.2 ms |
| Blocking `recvmsg` | 2 | 2,118 µs | 14.1 ms | 24.0 ms | 68.2 ms |

![Wire-to-book latency CDF](results/dev-vm/20261209/latency_cdf.png)

**What it shows**

- **Never sleeping is worth ~200× at the median.** Every path whose thread sleeps sits near
  1 ms. In a VM, a halted vCPU takes about a millisecond to wake for the next packet. The
  busy-poll socket and AF_XDP never sleep and reach 4.7 µs and 3.8 µs. The gap held at a
  quarter of the load, so it is wake-up cost, not queueing.
- **AF_XDP beats the busy-poll socket by ~20%**, even in generic mode on a veth, the
  weakest XDP mode. It skips the IP/UDP stack and the socket queue, and it has the
  tightest tail (p99.9 6.8 ms vs 21.5 ms).
- **Batching doesn't help a sleeping thread.** `recvmmsg` saves system calls but performs
  like plain blocking.
- **`SO_BUSY_POLL` does nothing on veth.** It polls the NIC's hardware queue, and a veth
  has none.
- **One thread beats two at this rate.** Handing every message to a book thread adds a
  cross-core transfer, and the book is never the bottleneck at ~40 k messages/s.

**Read the tails with care.** p99 and above are dominated by the simulator: on the VM it
can't send one packet per system call fast enough at the open, falls behind, and catches
up in bursts that queue at the receiver. The medians and the ranking of the paths are the
reliable results. Full analysis: [docs/05.results-dev-vm.md](docs/05.results-dev-vm.md);
raw data: [results/dev-vm/20261209/](results/dev-vm/20261209/).

**Test machine:** UTM virtual machine on an Apple Silicon Mac. Ubuntu 26.04, Linux 7.0,
aarch64, 6 vCPUs, 7.2 GB RAM. Feed handler on isolated cores 2–3 (`isolcpus`,
`nohz_full`), simulator on cores 4–5. Simulator and receiver are joined by a veth pair,
with the simulator in its own network namespace. AF_XDP runs in generic (copy) mode;
libxdp 1.6.2, libbpf 1.6.3, GCC 15.2.

### Correctness

| Check | Result |
|-------|--------|
| Full trading day parsed: 268,744,780 messages, 8.25 GB | 0 bad lengths, 0 unknown types |
| Fast book vs reference book (`std::map` based), compared after every update | identical across all 263,241,937 book updates |
| Heap allocations in the parse + book hot path | 0 |
| Fault suite: 4 receive paths × 2 threading models × 7 fault modes (drop, burst loss, reorder, duplicate, all combined, lost retransmissions, none) | **56/56** network-built books identical to the file replay |
| Simulator integration over veth (clean, faults, reproducible seeds, retransmission, timed replay) | 8/8 pass |
| Unit tests (GoogleTest) | 243 pass, also under ASan/UBSan and TSan |

### Component benchmarks

Measured on the development Mac (Apple Silicon, Release build).

| Component | Result |
|-----------|--------|
| File replay: ITCH parse + fast book update | ~5.5 M msgs/s, p50 125 ns per message |
| Exchange simulator, full day, max speed | 10.1 M msgs/s |
| SPSC ring handoff between two cores | ~60 ns one way, 92 M items/s |

## How it works

```
 EXCHANGE SIMULATOR (namespace exch)                 FEED HANDLER
 ┌──────────────────────────────────────┐            ┌──────────────────────────────────────────┐
 │ ITCH file ─► packer ─► pacer ─► faults ─► sender ──┼─ multicast ─► receive path (one of five)  │
 │               │                       │            │                │                         │
 │            history ◄── retransmission ◄┼── request ─┤        MoldUDP64 decode                  │
 │                         server ───────┼── reply ──►│                │                         │
 └──────────────────────────────────────┘            │        sequence gate (gaps, reorder,     │
                                                      │        duplicates, retransmission)       │
                                                      │                │  in order, exactly once │
                                                      │        ITCH parser ─► order book          │
                                                      └──────────────────────────────────────────┘
```

- **ITCH parser:** a `switch` on the message type reads big-endian fields straight from
  the receive buffer and calls a handler given as a template parameter, so the book update
  inlines into the parser. No copies, no allocation.
- **Order book:** a preallocated pool of 12-byte orders, an open-addressing hash map
  (linear probing, backward-shift deletion) from order ID to slot, and per-side sorted
  price levels with the best price at the back. Verified against a slow reference book.
- **Sequence gate:** buffers out-of-order packets, requests missing ranges from the
  retransmission server, drops duplicates, retries on timeout, and marks books stale if
  recovery fails. The no-gap path costs one comparison per packet.
- **AF_XDP path:** an eBPF program matches the feed's group and port and redirects those
  frames to an AF_XDP socket; everything else goes to the normal stack. User space owns
  the UMEM and the Fill/RX rings and parses Ethernet/IPv4/UDP itself.
- **Threading:** one thread does everything, or a receive thread hands messages to a book
  thread through a lock-free SPSC ring.
- **Exchange simulator:** replays an ITCH file as MoldUDP64 multicast at max speed, real
  speed, scaled speed or a time window. Seeded fault injection (drop, burst drop, reorder,
  duplicate), and a retransmission server that rebuilds any message from the file.
- **Measurement:** CPU counter timestamps (`cntvct_el0` / `rdtsc`) into preallocated
  arrays, percentiles computed after the run. Wire-to-book latency joins simulator send
  times with book-update times.

Design rationale: [docs/decisions.md](docs/decisions.md) · optimisation log:
[docs/optimisation-log.md](docs/optimisation-log.md) · full design:
[docs/00.project-design.md](docs/00.project-design.md)

## Build and test

Requires CMake ≥ 3.20, Ninja and a C++20 compiler. AF_XDP needs Linux with `libxdp-dev`,
`libbpf-dev` and `clang`; CMake then prints `AF_XDP support: ON` and also builds the XDP
program. Everything else builds on macOS too.

```bash
cmake --preset release && cmake --build --preset release
scripts/check.sh            # all unit tests (debug)
scripts/check.sh asan       # AddressSanitizer + UndefinedBehaviorSanitizer
scripts/check.sh tsan       # ThreadSanitizer
```

## Run

Get a day of NASDAQ sample data (not committed; ~8 GB unpacked):

```bash
scripts/fetch_itch.sh               # 12302019 into data/
```

File-based tools:

```bash
B=build-release
$B/feed_handler/itch_count   data/12302019.NASDAQ_ITCH50     # count and validate messages
$B/feed_handler/book_compare data/12302019.NASDAQ_ITCH50     # fast book vs reference book
$B/feed_handler/itch_replay  data/12302019.NASDAQ_ITCH50     # throughput and latency
```

Over the network (Linux):

```bash
scripts/net_up.sh                                            # namespace + veth pair

$B/feed_handler/feed_handler --path busypoll --core 2        # receiver
sudo $B/feed_handler/feed_handler --path xdp --iface veth1   # or AF_XDP

sudo ip netns exec exch $B/simulator/exch_sim --file data/12302019.NASDAQ_ITCH50 \
    --mode window --window-start 09:30:00 --window-end 09:31:00 --core 4
```

Verification and benchmarks:

```bash
scripts/sim_integration.sh                                   # simulator checks
scripts/fault_suite.sh data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll xdp
scripts/run_bench.sh   data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll kbusypoll xdp
python3 scripts/plot_latency.py results/<host>/<timestamp>   # table and charts
```

Machine tuning (core isolation, huge pages, socket buffers, perf access):
[docs/01.phase1.md](docs/01.phase1.md).

## Programs

| Program | What it does |
|---------|--------------|
| `feed_handler` | Network feed handler: `--path blocking\|recvmmsg\|busypoll\|kbusypoll\|xdp`, `--threads 1\|2` |
| `exch_sim` | Exchange simulator: multicast replay, pacing, faults, retransmission server |
| `mold_dump` | Debug receiver: gaps, duplicates, retransmission requests |
| `itch_count` | Count messages per type and validate framing |
| `book_compare` | Fast book vs reference book after every update |
| `itch_replay` | File → parser → book: throughput, latency, snapshots |
| `wire_latency` | Joins send times with book-update times: wire-to-book latency |
| `timer_bench`, `spsc_pingpong` | Timer cost; cross-core handoff latency |

## Repository layout

```
libs/common      byte order, ITCH file reader, clock, latency recorder, CPU utils, UDP socket, SPSC ring
libs/moldudp     MoldUDP64 codec, packet builder, retransmission request
simulator/       packer, history, pacer, fault injector, sender, retransmission server, exch_sim, mold_dump
feed_handler/    itch/ parser · book/ reference + fast book · recovery/ sequence gate ·
                 recv/ socket + AF_XDP sources · pipeline/ · bpf/ XDP program · apps/ · bench/ · tests/
scripts/         build and test, network setup, integration, fault suite, benchmarks, plotting
results/         benchmark summaries and charts
docs/            design, write-ups, decisions, optimisation log
```

## License

See [LICENSE](LICENSE).
