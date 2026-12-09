#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "fault_injector.h"
#include "pacer.h"

// Every exch_sim option, with the defaults from the design document.
struct SimConfig {
    std::string file;
    std::string group = "239.1.1.1";
    uint16_t port = 30001;
    std::string iface_addr = "10.10.0.1";
    bool multicast_loop = false;  // on = also deliver to this host (single-machine tests)
    uint16_t retrans_port = 30002;
    std::string session;  // empty = taken from the file name (e.g. 12302019)

    PacerConfig pacer;
    uint64_t batch_window_ns = 0;
    int window_pause_ms = 3000;  // window mode: idle time between fast-forward and window
    uint16_t max_msgs_per_packet = 0;
    uint64_t limit_messages = UINT64_MAX;

    FaultConfig faults;
    bool retrans_faults = false;
    uint16_t retrans_max = 1000;
    uint64_t retrans_delay_us = 0;

    int linger_s = 5;
    int heartbeat_ms = 1000;
    int core = -1;
    int retrans_core = -1;
    std::size_t send_times_max = 16'000'000;
    std::string out_dir = "sim-out";
};

// Parses argv into `config`. On failure returns false and sets `error`.
// Unknown options and bad values are errors (never silently ignored).
bool parseSimConfig(const std::vector<std::string>& args, SimConfig& config, std::string& error);

// "HH:MM:SS" or "HH:MM:SS.fraction" -> ns since midnight. False if malformed.
bool parseTimeOfDay(const std::string& text, uint64_t& ns);

// Session from the ITCH file name: "data/12302019.NASDAQ_ITCH50" -> "12302019".
std::string sessionFromFileName(const std::string& path);

void printSimUsage(std::ostream& out);
void printSimConfig(std::ostream& out, const SimConfig& config);
