# Kernel-Bypass Market Data Feed Handler

A low-latency market data feed handler that receives NASDAQ TotalView-ITCH 5.0 over
MoldUDP64 multicast and builds real-time order books. Kernel bypass, as used in HFT
systems, is the focus.

The same parser and order book sit behind three receive paths, so their latency can be
compared fairly:

1. **Standard sockets**: blocking UDP multicast receive, plus a `recvmmsg` batched variant.
2. **Busy-polling sockets**: non-blocking spin loop on an isolated core, plus the kernel's `SO_BUSY_POLL` variant.
3. **AF_XDP**: packets go from the NIC driver into user-space UMEM through an XDP/eBPF
   redirect, which skips most of the kernel network stack.

## Goals

- Zero-copy ITCH 5.0 parsing (big-endian fields, fixed-point prices, frequency-ordered dispatch).
- Allocation-free order book on the hot path: preallocated pools, an open-addressing order-ID map, and cache-aware price levels.
- An exchange simulator that replays ITCH files as MoldUDP64 packets, with replay-speed control, burst mode, fault injection (drops, reordering, duplicates) and a retransmission server.
- Sequence-gap detection and recovery: buffer, request, replay in order, drop duplicates, and mark books stale when recovery takes too long.
- Single-threaded and pipelined (lock-free SPSC ring) threading models.
- Honest latency measurement: calibrated hardware counter, preallocated sample buffers, and p50/p90/p99/p99.9/max over millions of messages.

## Roadmap

| Phase | Description | Status | Write-up |
|-------|-------------|--------|----------|
| 1 | Environment setup, system tuning and measurement harness | Done | [01](docs/01.phase1.md) |
| 2 | ITCH 5.0 parser and order book (file-based) | Done, verified on a full day | [03](docs/03.phase2-itch-and-book.md) |
| 3 | Exchange simulator (MoldUDP64 multicast replay + fault injection) | Done | [02](docs/02.exchange-simulator.md) |
| 4 | Baseline receiver with standard sockets | Done | [04](docs/04.network-feed-handler.md) |
| 5 | Gap detection and recovery | Done, books identical under faults | [04](docs/04.network-feed-handler.md) |
| 6 | Busy polling and threading model | Done | [04](docs/04.network-feed-handler.md) |
| 7 | AF_XDP kernel bypass | Done, verified on Linux (generic mode) | [04](docs/04.network-feed-handler.md) |
| 8 | Measurement, profiling and results | Dev-VM results done; bare-metal pending | [05](docs/05.results-dev-vm.md) |

Design: [docs/00.project-design.md](docs/00.project-design.md) ·
decisions: [docs/decisions.md](docs/decisions.md) ·
optimisation log: [docs/optimisation-log.md](docs/optimisation-log.md)

## Environment

Development and benchmarking happen on a single Linux virtual machine. The simulator and
the receiver talk over a `veth` pair, so AF_XDP runs in **generic (copy) mode**. Bypass
gains in this setup will be smaller than on bare metal with a NIC that supports native
zero-copy mode (for example Intel i40e/ice or NVIDIA mlx5).

| Component | Value |
|-----------|-------|
| OS | Ubuntu (latest release) |
| Kernel | `uname -r` |
| Architecture | `uname -m` |
| CPU | `lscpu` |
| vCPUs / RAM | `nproc` / `free -h` |
| Compiler | GCC 14 / Clang |
| Build | CMake + Ninja |
| Language | C++20 |

Every benchmark result records the kernel version, CPU model, NIC/driver and AF_XDP mode.

## Machine Setup

### 1. Packages

```bash
sudo apt update
sudo apt install -y build-essential gcc-14 g++-14 clang llvm lldb gdb \
  cmake ninja-build git ccache pkg-config \
  linux-tools-common linux-tools-generic linux-tools-$(uname -r) \
  linux-headers-$(uname -r) \
  libbpf-dev libxdp-dev xdp-tools libelf-dev zlib1g-dev \
  tcpdump iproute2 ethtool numactl
```

- `clang` / `llvm`: compile the XDP eBPF program.
- `linux-tools-*`: `perf`, `bpftool`, `cpupower`.
- `libbpf-dev` / `libxdp-dev` / `xdp-tools`: AF_XDP sockets and XDP program loading.
- `tcpdump` / `ethtool` / `iproute2`: packet inspection, NIC and interface configuration.
- `numactl`: CPU and memory pinning.

Flame graphs:

```bash
git clone https://github.com/brendangregg/FlameGraph.git ~/FlameGraph
```

### 2. Default compiler

```bash
sudo update-alternatives --install /usr/bin/gcc gcc /usr/bin/gcc-14 100 \
  --slave /usr/bin/g++ g++ /usr/bin/g++-14
gcc --version
```

### 3. Allow perf for a non-root user

```bash
echo 'kernel.perf_event_paranoid = 1' | sudo tee /etc/sysctl.d/99-perf.conf
echo 'kernel.kptr_restrict = 0'       | sudo tee -a /etc/sysctl.d/99-perf.conf
sudo sysctl --system
```

### 4. CPU isolation

Keep cores 0–1 for the OS and isolate the rest for the hot threads. Change the core list
to match your vCPU count. Edit `/etc/default/grub`:

```
GRUB_CMDLINE_LINUX_DEFAULT="quiet splash isolcpus=2,3 nohz_full=2,3 rcu_nocbs=2,3 irqaffinity=0,1"
```

```bash
sudo update-grub
sudo reboot
cat /sys/devices/system/cpu/isolated   # should print 2-3
```

### 5. CPU frequency and C-states

```bash
sudo cpupower frequency-set -g performance
sudo cpupower idle-set -D 0
```

Inside a VM these may be unavailable, because the host controls frequency and power
states. Write down whichever applies.

### 6. Huge pages (for AF_XDP UMEM)

```bash
echo 'vm.nr_hugepages = 512' | sudo tee /etc/sysctl.d/99-hugepages.conf
sudo sysctl --system
grep Huge /proc/meminfo
```

### 7. Socket buffer limits

```bash
cat <<'EOF' | sudo tee /etc/sysctl.d/99-net.conf
net.core.rmem_max = 268435456
net.core.rmem_default = 16777216
net.core.netdev_max_backlog = 250000
EOF
sudo sysctl --system
```

### 8. veth pair for simulator ↔ receiver

```bash
sudo ip link add veth0 type veth peer name veth1
sudo ip addr add 10.10.0.1/24 dev veth0
sudo ip addr add 10.10.0.2/24 dev veth1
sudo ip link set veth0 up
sudo ip link set veth1 up
sudo ip link set veth0 multicast on
sudo ip link set veth1 multicast on
sudo ip route add 239.0.0.0/8 dev veth0
```

These settings do not persist across reboots. Re-run them, or make them permanent with
netplan or systemd-networkd.

### 9. Verify the clock source

```bash
# x86_64: invariant TSC is required
grep -o -w 'constant_tsc\|nonstop_tsc' /proc/cpuinfo | sort -u

# all architectures
cat /sys/devices/system/clocksource/clocksource0/current_clocksource
```

On x86_64 the timestamp source is the invariant TSC (`rdtsc`). On arm64 it is the generic
timer counter (`CNTVCT_EL0`). Both are calibrated to nanoseconds at startup.

## Data

Sample NASDAQ TotalView-ITCH 5.0 files are available from NASDAQ's public
[ITCH sample data](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/). Data files are not
committed to this repository.

To download one day into `data/`:

```bash
scripts/fetch_itch.sh               # default day: 12302019
scripts/fetch_itch.sh --list        # list available days
```

## Build

```bash
cmake --preset release            # or: debug, relwithdebinfo, asan, tsan
cmake --build --preset release
```

On Linux with `libxdp-dev`, `libbpf-dev` and `clang` installed, CMake prints
`AF_XDP support: ON` and also builds the XDP program `feed_filter.bpf.o`. Everything else
builds on any POSIX system (macOS included).

## Tests

```bash
scripts/check.sh            # debug build + all unit tests
scripts/check.sh asan       # AddressSanitizer + UndefinedBehaviorSanitizer
scripts/check.sh tsan       # ThreadSanitizer
```

About 240 GoogleTest cases cover the byte readers, ITCH parser, both books (typed tests,
so each test runs on both), order pool, hash map, price levels, zero-allocation hot path,
MoldUDP64 codec, packer, history, pacer, fault injector, sender, retransmission server,
sequence gate state machine, SPSC ring (20 M-item two-thread stress) and sockets.

## Programs

| Program | What it does |
|---------|--------------|
| `feed_handler/itch_count` | Count messages per type and validate framing |
| `feed_handler/book_compare` | Fast book vs reference book, compared after every update |
| `feed_handler/itch_replay` | File → parser → book; throughput, latency, snapshots |
| `simulator/exch_sim` | Exchange simulator: MoldUDP64 multicast, pacing, faults, retransmission |
| `simulator/mold_dump` | Debug receiver: gaps, duplicates, retransmission requests |
| `feed_handler/feed_handler` | The network feed handler (`--path blocking\|recvmmsg\|busypoll\|kbusypoll\|xdp`, `--threads 1\|2`) |
| `feed_handler/wire_latency` | Joins simulator send times with book-done times: wire-to-book latency |
| `feed_handler/timer_bench`, `spsc_pingpong` | Micro-benchmarks: timer cost, cross-core handoff |

## Run

File-based (any OS):

```bash
B=build-release
$B/feed_handler/itch_count   data/12302019.NASDAQ_ITCH50
$B/feed_handler/book_compare data/12302019.NASDAQ_ITCH50
$B/feed_handler/itch_replay  data/12302019.NASDAQ_ITCH50 --sample-every 10
```

Network (Linux, after `scripts/net_up.sh`):

```bash
# receiver
$B/feed_handler/feed_handler --path busypoll --core 2

# exchange, in its own namespace: the 09:30 market open at real speed
sudo ip netns exec exch $B/simulator/exch_sim --file data/12302019.NASDAQ_ITCH50 \
    --mode window --window-start 09:30:00 --window-end 09:32:00 --core 1
```

Single machine without namespaces (e.g. macOS), over loopback:

```bash
$B/feed_handler/feed_handler --iface-addr 127.0.0.1 --retrans-addr 127.0.0.1
$B/simulator/exch_sim --file data/12302019.NASDAQ_ITCH50 --iface-addr 127.0.0.1 \
    --multicast-loop on --mode scaled --speed 2000 --batch-window-ns 1000000
```

Verification and benchmarks (Linux):

```bash
scripts/sim_integration.sh                     # simulator: clean, faults, retransmission, timed
scripts/fault_suite.sh data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll xdp
scripts/run_bench.sh   data/12302019.NASDAQ_ITCH50 blocking recvmmsg busypoll kbusypoll xdp
python3 scripts/plot_latency.py results/<host>/<timestamp>
```

## Results

Wire-to-book latency at the 09:30 market open, real speed, on the Linux dev VM (arm64,
generic XDP on veth). The full table, charts and caveats are in
[docs/05.results-dev-vm.md](docs/05.results-dev-vm.md).

| Receive path (1 thread) | p50 | p99.9 |
|-------------------------|-----|-------|
| **AF_XDP** | **3.8 µs** | **6.8 ms** |
| Busy-poll socket | 4.7 µs | 21.5 ms |
| `recvmmsg` | 995 µs | 17.1 ms |
| Blocking `recvmsg` | 1,035 µs | 19.0 ms |
| `SO_BUSY_POLL` | 1,129 µs | 21.7 ms |

Never sleeping gives about 200× at the median; AF_XDP adds about 20% on top and has the
tightest tail. The ms-level tails come from the simulator sending in bursts on the VM, not
from the feed handler. Bare-metal numbers are still to come.

Correctness:

| Check | Result |
|-------|--------|
| Full day parsed (268,744,780 messages) | 0 bad lengths, 0 unknown types |
| Fast book vs reference book | identical after all 263,241,937 book updates |
| Hot path heap allocations | 0 |
| Fault suite (Linux): 4 paths × 2 thread models × 7 fault modes | **56/56** books identical to the file replay |
| File replay, parse + book (Mac) | ~5.5 M msgs/s, p50 125 ns |
| SPSC ring handoff (Mac) | ~60 ns one way, 92 M items/s |

## Repository layout

```
libs/common      byte order, ITCH file reader, clock/arch, latency recorder, CPU utils, UDP socket, SPSC ring
libs/moldudp     MoldUDP64 codec, packet builder, retransmission request
simulator/       packer, history, pacer, fault injector, sender, retransmission server, exch_sim, mold_dump
feed_handler/    itch/ parser · book/ reference + fast book · recovery/ sequence gate ·
                 recv/ socket + AF_XDP sources · pipeline/ · bpf/ XDP program · apps/ · bench/ · tests/
scripts/         build/test, network setup, integration, fault suite, benchmarks, plotting
docs/            design, phase write-ups, decisions, optimisation log
```

## License

See [LICENSE](LICENSE).
