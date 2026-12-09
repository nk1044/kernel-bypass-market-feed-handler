// mold_dump: a small debug receiver for checking the simulator.
//
// Joins the multicast group, decodes every MoldUDP64 packet and tracks the
// expected sequence number. Prints gaps, duplicates and a summary at the end
// of the session. With --request it also asks the retransmission server for
// a range and prints what comes back.
//
// Usage: mold_dump [options]
//   --group IP           multicast group (239.1.1.1)
//   --port N             feed port (30001)
//   --iface-addr IP      local interface to join on (10.10.0.2)
//   --retrans-addr IP    retransmission server (10.10.0.1)
//   --retrans-port N     (30002)
//   --request SEQ,COUNT  send one retransmission request and print the reply
//   --session TEXT       session for --request (otherwise learned from the first packet)
//   --gaps-file PATH     write every gap as "first,count" lines
//   --verbose            one line per packet
//   --idle-exit-s N      exit if nothing arrives for N seconds (default 10)

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "common/clock.h"
#include "common/udp_socket.h"
#include "moldudp/moldudp64.h"
#include "moldudp/packet_builder.h"
#include "moldudp/request.h"

using namespace std;

struct Options {
    string group = "239.1.1.1";
    uint16_t port = 30001;
    string iface_addr = "10.10.0.2";
    string retrans_addr = "10.10.0.1";
    uint16_t retrans_port = 30002;
    uint64_t request_seq = 0;
    uint16_t request_count = 0;
    string session;
    string gaps_file;
    bool verbose = false;
    int idle_exit_s = 10;
};

struct Gap {
    uint64_t first;
    uint64_t count;
};

bool parseOptions(int argc, char* argv[], Options& opt) {
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        bool has_value = i + 1 < argc;

        if (arg == "--verbose") {
            opt.verbose = true;
        } else if (arg == "--group" && has_value) {
            opt.group = argv[++i];
        } else if (arg == "--port" && has_value) {
            opt.port = static_cast<uint16_t>(stoul(argv[++i]));
        } else if (arg == "--iface-addr" && has_value) {
            opt.iface_addr = argv[++i];
        } else if (arg == "--retrans-addr" && has_value) {
            opt.retrans_addr = argv[++i];
        } else if (arg == "--retrans-port" && has_value) {
            opt.retrans_port = static_cast<uint16_t>(stoul(argv[++i]));
        } else if (arg == "--request" && has_value) {
            string value = argv[++i];
            auto comma = value.find(',');
            if (comma == string::npos) {
                return false;
            }
            opt.request_seq = stoull(value.substr(0, comma));
            opt.request_count = static_cast<uint16_t>(stoul(value.substr(comma + 1)));
        } else if (arg == "--session" && has_value) {
            opt.session = argv[++i];
        } else if (arg == "--gaps-file" && has_value) {
            opt.gaps_file = argv[++i];
        } else if (arg == "--idle-exit-s" && has_value) {
            opt.idle_exit_s = stoi(argv[++i]);
        } else {
            cerr << "Unknown or incomplete option: " << arg << endl;
            return false;
        }
    }
    return true;
}

// Sends one request and prints every reply packet until 1 s of silence.
int doRequest(const Options& opt, const moldudp::Session& session) {
    UdpSocket socket;
    socket.bind(makeAddress(opt.iface_addr, 0));
    socket.setReceiveTimeoutMs(1000);

    moldudp::Request request;
    request.session = session;
    request.sequence = opt.request_seq;
    request.count = opt.request_count;

    uint8_t bytes[moldudp::REQUEST_SIZE];
    moldudp::encodeRequest(request, bytes);
    socket.sendTo(bytes, sizeof(bytes), makeAddress(opt.retrans_addr, opt.retrans_port));

    cout << "requested " << opt.request_count << " messages from " << opt.request_seq << '\n';

    uint64_t received = 0;
    uint8_t buffer[2048];
    while (true) {
        long n = socket.receiveFrom(buffer, sizeof(buffer), nullptr);
        if (n <= 0) {
            break;
        }

        moldudp::PacketView view;
        if (moldudp::decodePacket(buffer, static_cast<size_t>(n), view) != moldudp::DecodeStatus::Ok) {
            cout << "  bad reply packet (" << n << " bytes)\n";
            continue;
        }

        cout << "  reply seq=" << view.sequence << " count=" << view.count
             << " size=" << n << " first type=";
        size_t offset = 0;
        moldudp::MessageView msg;
        if (view.next(offset, msg)) {
            cout << static_cast<char>(msg.data[0]);
        }
        cout << '\n';
        received += view.count;
    }

    cout << "received " << received << " messages\n";
    return received == opt.request_count ? 0 : 1;
}

int main(int argc, char* argv[]) {
    Options opt;
    if (!parseOptions(argc, argv, opt)) {
        return 1;
    }

    try {
        if (opt.request_count > 0 && !opt.session.empty()) {
            return doRequest(opt, moldudp::makeSession(opt.session));
        }

        UdpSocket socket;
        socket.setReuseAddress();
        socket.bind(makeAddress("0.0.0.0", opt.port));
        socket.joinMulticastGroup(opt.group, opt.iface_addr);
        socket.setReceiveBuffer(64 * 1024 * 1024);
        socket.setReceiveTimeoutMs(1000);

        cout << "listening on " << opt.group << ':' << opt.port << " via " << opt.iface_addr << '\n';

        uint64_t expected = 1;
        uint64_t packets = 0;
        uint64_t messages = 0;
        uint64_t heartbeats = 0;
        uint64_t duplicates = 0;
        uint64_t overlaps = 0;
        uint64_t bad = 0;
        uint64_t missing = 0;
        vector<Gap> gaps;
        moldudp::Session session {};
        bool have_session = false;
        bool ended = false;
        int idle_seconds = 0;
        uint64_t first_ns = 0;
        uint64_t last_ns = 0;

        uint8_t buffer[2048];

        while (!ended) {
            long n = socket.receiveFrom(buffer, sizeof(buffer), nullptr);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    if (++idle_seconds >= opt.idle_exit_s) {
                        cout << "no packets for " << idle_seconds << " s, stopping\n";
                        break;
                    }
                    continue;
                }
                break;
            }
            idle_seconds = 0;

            uint64_t now = monotonicNs();
            if (packets == 0) {
                first_ns = now;
            }
            last_ns = now;
            packets++;

            moldudp::PacketView view;
            if (moldudp::decodePacket(buffer, static_cast<size_t>(n), view) != moldudp::DecodeStatus::Ok) {
                bad++;
                continue;
            }

            if (!have_session) {
                copy(view.session.begin(), view.session.end(), session.begin());
                have_session = true;
                cout << "session '" << view.session << "'\n";

                if (opt.request_count > 0) {
                    return doRequest(opt, session);
                }
            }

            if (opt.verbose) {
                cout << "seq=" << view.sequence << " count=" << view.count << " size=" << n << '\n';
            }

            if (view.kind == moldudp::PacketKind::EndOfSession) {
                ended = true;
                if (view.sequence > expected) {
                    gaps.push_back({expected, view.sequence - expected});
                    missing += view.sequence - expected;
                }
                break;
            }

            // A heartbeat says "the next message is view.sequence".
            uint64_t first = view.sequence;
            uint64_t count = view.kind == moldudp::PacketKind::Heartbeat ? 0 : view.count;
            if (view.kind == moldudp::PacketKind::Heartbeat) {
                heartbeats++;
            }

            if (first > expected) {
                gaps.push_back({expected, first - expected});
                missing += first - expected;
                expected = first + count;
            } else if (count > 0 && first + count <= expected) {
                duplicates++;  // old packet: duplicate, or a late reordered one
            } else if (first < expected) {
                overlaps++;
                expected = first + count;
            } else {
                expected = first + count;
            }
            messages += count;
        }

        double seconds = static_cast<double>(last_ns - first_ns) / 1e9;

        cout << "\npackets:          " << packets << '\n'
             << "messages:         " << messages << '\n'
             << "heartbeats:       " << heartbeats << '\n'
             << "gaps:             " << gaps.size() << " (" << missing << " messages missing)\n"
             << "old/duplicate:    " << duplicates << '\n'
             << "partial overlaps: " << overlaps << '\n'
             << "bad packets:      " << bad << '\n'
             << "end of session:   " << (ended ? "yes" : "no") << '\n'
             << "next expected:    " << expected << '\n'
             << "rate:             " << (seconds > 0 ? static_cast<double>(messages) / seconds / 1e6 : 0)
             << " M msgs/s over " << seconds << " s\n";

        for (size_t i = 0; i < gaps.size() && i < 20; ++i) {
            cout << "  gap at " << gaps[i].first << " (" << gaps[i].count << " messages)\n";
        }

        if (!opt.gaps_file.empty()) {
            ofstream out(opt.gaps_file);
            out << "first,count\n";
            for (const auto& gap : gaps) {
                out << gap.first << ',' << gap.count << '\n';
            }
        }

        return 0;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
