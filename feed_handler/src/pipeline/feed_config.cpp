#include "pipeline/feed_config.h"

#include <ostream>

namespace {

bool toU64(const std::string& text, uint64_t& out) {
    try {
        std::size_t used = 0;
        out = std::stoull(text, &used);
        return used == text.size() && !text.empty() && text[0] != '-';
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

bool toPort(const std::string& text, uint16_t& out) {
    uint64_t value = 0;
    if (!toU64(text, value) || value == 0 || value > 65535) {
        return false;
    }
    out = static_cast<uint16_t>(value);
    return true;
}

bool toOnOff(const std::string& text, bool& out) {
    if (text == "on" || text == "1" || text == "yes") {
        out = true;
        return true;
    }
    if (text == "off" || text == "0" || text == "no") {
        out = false;
        return true;
    }
    return false;
}

}  // namespace

bool parseFeedConfig(const std::vector<std::string>& args, FeedConfig& c, std::string& error) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& option = args[i];

        if (option == "--help" || option == "-h") {
            error = "help";
            return false;
        }
        if (i + 1 >= args.size()) {
            error = "missing value for " + option;
            return false;
        }

        const std::string& value = args[++i];
        bool ok = true;
        uint64_t number = 0;

        if (option == "--path") {
            c.path = value;
            ok = value == "blocking" || value == "recvmmsg" || value == "busypoll" ||
                 value == "kbusypoll" || value == "xdp";
        } else if (option == "--threads") {
            ok = toInt(value, c.threads) && (c.threads == 1 || c.threads == 2);
        } else if (option == "--group") {
            c.group = value;
        } else if (option == "--port") {
            ok = toPort(value, c.port);
        } else if (option == "--iface-addr") {
            c.iface_addr = value;
        } else if (option == "--session") {
            c.session = value;
            ok = value.size() <= 10;
        } else if (option == "--retrans-addr") {
            c.retrans_addr = value;
        } else if (option == "--retrans-port") {
            ok = toPort(value, c.retrans_port);
        } else if (option == "--batch") {
            ok = toInt(value, c.batch) && c.batch >= 1 && c.batch <= 64;
        } else if (option == "--rcvbuf") {
            ok = toInt(value, c.rcvbuf) && c.rcvbuf > 0;
        } else if (option == "--busy-poll-us") {
            ok = toInt(value, c.busy_poll_us) && c.busy_poll_us > 0;
        } else if (option == "--kernel-ts") {
            ok = toOnOff(value, c.kernel_timestamps);
        } else if (option == "--iface") {
            c.iface = value;
        } else if (option == "--queue") {
            ok = toInt(value, c.queue) && c.queue >= 0;
        } else if (option == "--xdp-mode") {
            c.xdp_mode = value;
            ok = value == "skb" || value == "drv";
        } else if (option == "--zero-copy") {
            ok = toOnOff(value, c.zero_copy);
        } else if (option == "--bpf-object") {
            c.bpf_object = value;
        } else if (option == "--core") {
            ok = toInt(value, c.core);
        } else if (option == "--book-core") {
            ok = toInt(value, c.book_core);
        } else if (option == "--ring-size") {
            ok = toU64(value, number) && number >= 2 && (number & (number - 1)) == 0;
            c.ring_size = static_cast<std::size_t>(number);
        } else if (option == "--buffer-slots") {
            ok = toU64(value, number) && number > 0;
            c.gate.buffer_slots = static_cast<std::size_t>(number);
        } else if (option == "--request-timeout-ms") {
            ok = toU64(value, number) && number > 0;
            c.gate.request_timeout_ns = number * 1'000'000ULL;
        } else if (option == "--max-retries") {
            ok = toInt(value, c.gate.max_retries) && c.gate.max_retries >= 0;
        } else if (option == "--warmup") {
            ok = toU64(value, c.warmup);
        } else if (option == "--sample-every") {
            ok = toU64(value, number) && number > 0;
            c.sample_every = static_cast<uint32_t>(number);
        } else if (option == "--max-samples") {
            ok = toU64(value, number);
            c.max_samples = static_cast<std::size_t>(number);
        } else if (option == "--csv") {
            c.csv = value;
        } else if (option == "--e2e-every") {
            ok = toU64(value, number) && number > 0;
            c.e2e_every = static_cast<uint32_t>(number);
        } else if (option == "--e2e-file") {
            c.e2e_file = value;
        } else if (option == "--snapshot-at") {
            ok = toU64(value, c.snapshot_at);
        } else if (option == "--snapshot-file") {
            c.snapshot_file = value;
        } else if (option == "--depth") {
            ok = toU64(value, number) && number > 0;
            c.depth = static_cast<std::size_t>(number);
        } else if (option == "--idle-exit-s") {
            ok = toInt(value, c.idle_exit_s) && c.idle_exit_s > 0;
        } else {
            error = "unknown option " + option;
            return false;
        }

        if (!ok) {
            error = "invalid value '" + value + "' for " + option;
            return false;
        }
    }
    return true;
}

void printFeedUsage(std::ostream& out) {
    out << "Usage: feed_handler [options]\n"
           "Receive path\n"
           "  --path blocking|recvmmsg|busypoll|kbusypoll|xdp   (blocking)\n"
           "  --threads 1|2              1 = single thread, 2 = receive + book threads (1)\n"
           "  --core N / --book-core N   pin the receive / book thread\n"
           "Feed\n"
           "  --group IP --port N        multicast feed (239.1.1.1:30001)\n"
           "  --iface-addr IP            local interface address (10.10.0.2)\n"
           "  --session TEXT             expected session (default: first one seen)\n"
           "  --retrans-addr IP          retransmission server (10.10.0.1)\n"
           "  --retrans-port N           (30002)\n"
           "Sockets\n"
           "  --batch N                  packets per recvmmsg (32)\n"
           "  --rcvbuf BYTES             SO_RCVBUF (64 MB)\n"
           "  --busy-poll-us N           SO_BUSY_POLL time for kbusypoll (50)\n"
           "  --kernel-ts on|off         SO_TIMESTAMPNS kernel timestamps (on)\n"
           "AF_XDP\n"
           "  --iface NAME               interface (veth1)\n"
           "  --queue N                  RX queue (0)\n"
           "  --xdp-mode skb|drv         generic or native XDP (skb)\n"
           "  --zero-copy on|off         XDP_ZEROCOPY bind (off)\n"
           "  --bpf-object PATH          compiled XDP program (feed_filter.bpf.o)\n"
           "Recovery\n"
           "  --buffer-slots N           reorder buffer packets (4096)\n"
           "  --request-timeout-ms N     (20)\n"
           "  --max-retries N            (5)\n"
           "Measurement\n"
           "  --warmup N                 messages not measured (100000)\n"
           "  --sample-every N           keep 1 of N latency samples (1)\n"
           "  --csv PATH                 write raw per-message latency samples\n"
           "  --e2e-every N --e2e-file PATH   book-done times for wire_latency (64)\n"
           "  --snapshot-at SEQ --snapshot-file PATH --depth D   book snapshot\n"
           "  --idle-exit-s N            stop after N idle seconds (10)\n";
}

void printFeedConfig(std::ostream& out, const FeedConfig& c) {
    out << "path:            " << c.path << ", " << c.threads << " thread(s)\n"
        << "feed:            " << c.group << ':' << c.port << " via " << c.iface_addr << '\n'
        << "retransmission:  " << c.retrans_addr << ':' << c.retrans_port << '\n'
        << "cores:           receive " << c.core << ", book " << c.book_core << '\n';
    if (c.path == "xdp") {
        out << "xdp:             " << c.iface << " queue " << c.queue << ", mode " << c.xdp_mode
            << (c.zero_copy ? ", zero-copy" : ", copy") << '\n';
    }
}
