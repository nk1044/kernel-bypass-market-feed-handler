#include "sim_config.h"

#include <ostream>
#include <stdexcept>

namespace {

// Small helpers that turn text into numbers and say clearly what went wrong.

bool toU64(const std::string& text, uint64_t& out) {
    try {
        std::size_t used = 0;
        out = std::stoull(text, &used);
        return used == text.size() && text[0] != '-';
    } catch (...) {
        return false;
    }
}

bool toInt(const std::string& text, int& out) {
    try {
        std::size_t used = 0;
        out = std::stoi(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool toDouble(const std::string& text, double& out) {
    try {
        std::size_t used = 0;
        out = std::stod(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool toProbability(const std::string& text, double& out) {
    return toDouble(text, out) && out >= 0.0 && out <= 1.0;
}

bool toPort(const std::string& text, uint16_t& out) {
    uint64_t value = 0;
    if (!toU64(text, value) || value == 0 || value > 65535) {
        return false;
    }
    out = static_cast<uint16_t>(value);
    return true;
}

// "0.01,5" -> probability 0.01, count 5
bool toProbabilityAndCount(const std::string& text, double& probability, uint32_t& count) {
    auto comma = text.find(',');
    if (comma == std::string::npos) {
        return false;
    }
    uint64_t n = 0;
    if (!toProbability(text.substr(0, comma), probability) ||
        !toU64(text.substr(comma + 1), n) || n == 0 || n > 1'000'000) {
        return false;
    }
    count = static_cast<uint32_t>(n);
    return true;
}

}  // namespace

bool parseTimeOfDay(const std::string& text, uint64_t& ns) {
    // HH:MM:SS[.fraction]
    if (text.size() < 8 || text[2] != ':' || text[5] != ':') {
        return false;
    }

    int h = 0;
    int m = 0;
    int s = 0;
    if (!toInt(text.substr(0, 2), h) || !toInt(text.substr(3, 2), m) ||
        !toInt(text.substr(6, 2), s) || h > 23 || m > 59 || s > 59 || h < 0 || m < 0 || s < 0) {
        return false;
    }

    uint64_t fraction_ns = 0;
    if (text.size() > 8) {
        if (text[8] != '.' || text.size() > 18) {
            return false;
        }
        std::string digits = text.substr(9);
        digits.resize(9, '0');  // ".5" -> 500000000 ns
        if (!toU64(digits, fraction_ns)) {
            return false;
        }
    }

    ns = (static_cast<uint64_t>(h) * 3600 + static_cast<uint64_t>(m) * 60 +
          static_cast<uint64_t>(s)) * 1'000'000'000ULL + fraction_ns;
    return true;
}

std::string sessionFromFileName(const std::string& path) {
    std::string name = path.substr(path.find_last_of('/') + 1);
    std::string session = name.substr(0, name.find('.'));
    if (session.size() > 10) {
        session.resize(10);
    }
    return session.empty() ? "SESSION" : session;
}

bool parseSimConfig(const std::vector<std::string>& args, SimConfig& config, std::string& error) {
    std::string window_start;
    std::string window_end;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& option = args[i];

        if (option == "--help" || option == "-h") {
            error = "help";
            return false;
        }

        // Every option takes exactly one value.
        if (i + 1 >= args.size()) {
            error = "missing value for " + option;
            return false;
        }
        const std::string& value = args[++i];
        bool ok = true;
        uint64_t number = 0;

        if (option == "--file") {
            config.file = value;
        } else if (option == "--group") {
            config.group = value;
        } else if (option == "--port") {
            ok = toPort(value, config.port);
        } else if (option == "--iface-addr") {
            config.iface_addr = value;
        } else if (option == "--multicast-loop") {
            config.multicast_loop = (value == "on" || value == "1" || value == "yes");
            ok = config.multicast_loop || value == "off" || value == "0" || value == "no";
        } else if (option == "--retrans-port") {
            ok = toPort(value, config.retrans_port);
        } else if (option == "--session") {
            config.session = value;
            ok = !value.empty() && value.size() <= 10;
        } else if (option == "--mode") {
            if (value == "max") {
                config.pacer.mode = PaceMode::Max;
            } else if (value == "realtime") {
                config.pacer.mode = PaceMode::Realtime;
            } else if (value == "scaled") {
                config.pacer.mode = PaceMode::Scaled;
            } else if (value == "window") {
                config.pacer.mode = PaceMode::Window;
            } else {
                ok = false;
            }
        } else if (option == "--speed") {
            ok = toDouble(value, config.pacer.speed) && config.pacer.speed > 0;
        } else if (option == "--window-start") {
            window_start = value;
            ok = parseTimeOfDay(value, config.pacer.window_start);
        } else if (option == "--window-end") {
            window_end = value;
            ok = parseTimeOfDay(value, config.pacer.window_end);
        } else if (option == "--spin-threshold-us") {
            ok = toU64(value, number);
            config.pacer.spin_threshold_ns = number * 1000;
        } else if (option == "--window-pause-ms") {
            ok = toInt(value, config.window_pause_ms) && config.window_pause_ms >= 0;
        } else if (option == "--batch-window-ns") {
            ok = toU64(value, config.batch_window_ns);
        } else if (option == "--max-msgs-per-packet") {
            ok = toU64(value, number) && number > 0 && number < 65535;
            config.max_msgs_per_packet = static_cast<uint16_t>(number);
        } else if (option == "--limit-messages") {
            ok = toU64(value, config.limit_messages) && config.limit_messages > 0;
        } else if (option == "--drop") {
            ok = toProbability(value, config.faults.drop);
        } else if (option == "--burst-drop") {
            ok = toProbabilityAndCount(value, config.faults.burst_drop, config.faults.burst_length);
        } else if (option == "--reorder") {
            ok = toProbabilityAndCount(value, config.faults.reorder, config.faults.reorder_distance);
        } else if (option == "--duplicate") {
            ok = toProbability(value, config.faults.duplicate);
        } else if (option == "--seed") {
            ok = toU64(value, config.faults.seed);
        } else if (option == "--retrans-faults") {
            config.retrans_faults = (value == "on" || value == "1" || value == "yes");
            ok = config.retrans_faults || value == "off" || value == "0" || value == "no";
        } else if (option == "--retrans-max") {
            ok = toU64(value, number) && number > 0 && number <= 65535;
            config.retrans_max = static_cast<uint16_t>(number);
        } else if (option == "--retrans-delay-us") {
            ok = toU64(value, config.retrans_delay_us);
        } else if (option == "--linger-s") {
            ok = toInt(value, config.linger_s) && config.linger_s >= 0;
        } else if (option == "--heartbeat-ms") {
            ok = toInt(value, config.heartbeat_ms) && config.heartbeat_ms > 0;
        } else if (option == "--core") {
            ok = toInt(value, config.core);
        } else if (option == "--retrans-core") {
            ok = toInt(value, config.retrans_core);
        } else if (option == "--send-times-max") {
            ok = toU64(value, number);
            config.send_times_max = static_cast<std::size_t>(number);
        } else if (option == "--out") {
            config.out_dir = value;
        } else {
            error = "unknown option " + option;
            return false;
        }

        if (!ok) {
            error = "invalid value '" + value + "' for " + option;
            return false;
        }
    }

    if (config.file.empty()) {
        error = "--file is required";
        return false;
    }

    if (config.pacer.mode == PaceMode::Window) {
        if (window_start.empty() || window_end.empty()) {
            error = "--mode window needs --window-start and --window-end";
            return false;
        }
        if (config.pacer.window_end <= config.pacer.window_start) {
            error = "--window-end must be after --window-start";
            return false;
        }
    }

    if (config.session.empty()) {
        config.session = sessionFromFileName(config.file);
    }

    return true;
}

void printSimUsage(std::ostream& out) {
    out << "Usage: exch_sim --file PATH [options]\n"
           "  --group IP                 multicast group (239.1.1.1)\n"
           "  --port N                   feed port (30001)\n"
           "  --iface-addr IP            interface to send from (10.10.0.1)\n"
           "  --multicast-loop on|off    deliver to this host too (off; on for loopback tests)\n"
           "  --retrans-port N           retransmission port (30002)\n"
           "  --session TEXT             MoldUDP64 session, <= 10 chars (file date)\n"
           "  --mode max|realtime|scaled|window   pacing (max)\n"
           "  --speed X                  speed factor for scaled/window (1.0)\n"
           "  --window-start HH:MM:SS    window mode start (ITCH time)\n"
           "  --window-end HH:MM:SS      window mode end\n"
           "  --spin-threshold-us N      timed modes: sleep until N us before a send, then spin (200);\n"
           "                             large = always spin (precise, burns the core)\n"
           "  --window-pause-ms N        window mode: pause after fast-forward so the receiver\n"
           "                             drains its backlog before timing starts (3000)\n"
           "  --batch-window-ns N        timestamp spread allowed in one packet (0)\n"
           "  --max-msgs-per-packet N    extra packing limit\n"
           "  --limit-messages N         stop after N messages\n"
           "  --drop P                   random drop probability\n"
           "  --burst-drop P,K           burst drop probability and length\n"
           "  --reorder P,M              reorder probability and distance\n"
           "  --duplicate P              duplicate probability\n"
           "  --seed N                   fault PRNG seed (1)\n"
           "  --retrans-faults on|off    also fault retransmission replies\n"
           "  --retrans-max N            max messages per request (1000)\n"
           "  --retrans-delay-us N       delay before each reply (0)\n"
           "  --linger-s N               keep retrans server up after the end (5)\n"
           "  --heartbeat-ms N           heartbeat interval in timed modes (1000)\n"
           "  --core N                   pin the main thread\n"
           "  --retrans-core N           pin the retransmission thread\n"
           "  --send-times-max N         max send-time records kept (16000000)\n"
           "  --out DIR                  output directory (sim-out)\n";
}

void printSimConfig(std::ostream& out, const SimConfig& c) {
    const char* modes[] = {"max", "realtime", "scaled", "window"};

    out << "file:            " << c.file << '\n'
        << "session:         " << c.session << '\n'
        << "feed:            " << c.group << ':' << c.port << " via " << c.iface_addr << '\n'
        << "retransmission:  " << c.iface_addr << ':' << c.retrans_port
        << " (max " << c.retrans_max << " msgs, faults " << (c.retrans_faults ? "on" : "off") << ")\n"
        << "mode:            " << modes[static_cast<int>(c.pacer.mode)] << ", speed " << c.pacer.speed << '\n'
        << "faults:          drop " << c.faults.drop
        << ", burst " << c.faults.burst_drop << 'x' << c.faults.burst_length
        << ", reorder " << c.faults.reorder << '@' << c.faults.reorder_distance
        << ", duplicate " << c.faults.duplicate << ", seed " << c.faults.seed << '\n'
        << "output:          " << c.out_dir << '\n';
}
