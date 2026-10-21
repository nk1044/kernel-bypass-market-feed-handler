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

| Phase | Description |
|-------|-------------|
| 1 | Environment setup, system tuning and measurement harness |
| 2 | ITCH 5.0 parser and order book (file-based) |
| 3 | Exchange simulator (MoldUDP64 multicast replay + fault injection) |
| 4 | Baseline receiver with standard sockets |
| 5 | Gap detection and recovery |
| 6 | Busy polling and threading model |
| 7 | AF_XDP kernel bypass |
| 8 | Measurement, profiling and results |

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

## Build and Run

Release build (optimised, use this for timing):

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
./build-release/market_feed_handler ./data/12302019.NASDAQ_ITCH50
```

## Tests

Unit tests use GoogleTest, which CMake downloads the first time you configure.

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
ctest --test-dir build-release --output-on-failure
```

Run one test binary directly (shows each test by name):

```bash
./build-release/libs/libs_tests
./build-release/libs/libs_tests --gtest_filter='ByteOrderTest.*48*'   # only matching tests
```

## License

See [LICENSE](LICENSE).
