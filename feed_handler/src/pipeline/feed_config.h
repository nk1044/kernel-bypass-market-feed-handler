#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "recovery/sequence_gate.h"

// Every feed_handler option.
struct FeedConfig {
    // Which receive path: blocking | recvmmsg | busypoll | kbusypoll | xdp
    std::string path = "blocking";
    int threads = 1;  // 1 = Model A (single thread), 2 = Model B (receive + book threads)

    // Feed
    std::string group = "239.1.1.1";
    uint16_t port = 30001;
    std::string iface_addr = "10.10.0.2";
    std::string session;  // empty = accept the first session seen

    // Retransmission server
    std::string retrans_addr = "10.10.0.1";
    uint16_t retrans_port = 30002;

    // Socket paths
    int batch = 32;
    int rcvbuf = 64 * 1024 * 1024;
    int busy_poll_us = 50;
    bool kernel_timestamps = true;

    // AF_XDP path
    std::string iface = "veth1";
    int queue = 0;
    std::string xdp_mode = "skb";   // skb (generic) | drv (native)
    bool zero_copy = false;
    std::string bpf_object;         // path to feed_filter.bpf.o (default: next to the binary)

    // Threads / cores
    int core = -1;
    int book_core = -1;
    std::size_t ring_size = 65536;

    // Recovery
    recovery::GateConfig gate;

    // Measurement
    uint64_t warmup = 100'000;         // messages not measured at the start
    uint32_t sample_every = 1;
    std::size_t max_samples = 50'000'000;
    std::string csv;                   // per-message latency samples (ticks)
    uint32_t e2e_every = 64;           // record book-done time of every Nth message
    std::string e2e_file;              // where to write them (for wire_latency)

    // Book output
    uint64_t snapshot_at = 0;
    std::string snapshot_file = "snapshot.txt";
    std::size_t depth = 5;

    int idle_exit_s = 10;              // stop if nothing arrives for this long
};

bool parseFeedConfig(const std::vector<std::string>& args, FeedConfig& config, std::string& error);
void printFeedUsage(std::ostream& out);
void printFeedConfig(std::ostream& out, const FeedConfig& config);
