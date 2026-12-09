// exch_sim: the exchange simulator.
//
// Replays an ITCH file as MoldUDP64 packets over UDP multicast, like NASDAQ,
// with optional pacing, fault injection and a retransmission server.
//
// Main loop, per packet:
//   1. Packer       builds the next packet from the file
//   2. History      publishes it (BEFORE faults: a dropped packet was still "sent")
//   3. Pacer        waits for its send time (timed modes only)
//   4. Faults       decide: send / drop / hold / duplicate
//   5. Sender       puts it on the wire and the send time is recorded
//
// Run it inside the simulator's network namespace:
//   sudo ip netns exec exch ./build-release/simulator/exch_sim --file data/12302019.NASDAQ_ITCH50

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/itch_file_reader.h"
#include "fault_injector.h"
#include "history.h"
#include "moldudp/packet_builder.h"
#include "packer.h"
#include "pacer.h"
#include "retrans_server.h"
#include "sender.h"
#include "sim_config.h"

using namespace std;

namespace {

atomic<bool> g_stop{false};

// Only sets a flag: nothing else is safe inside a signal handler.
void onSignal(int) {
    g_stop = true;
}

// (first sequence of a data packet, monotonic ns just before it was sent)
struct SendTime {
    uint64_t sequence;
    uint64_t time_ns;
};

struct Counters {
    uint64_t heartbeats = 0;
    uint64_t data_packets = 0;  // data packets handed to the sender (after faults)
};

}  // namespace

int main(int argc, char* argv[]) {
    SimConfig config;
    string error;

    if (!parseSimConfig(vector<string>(argv + 1, argv + argc), config, error)) {
        if (error != "help") {
            cerr << "error: " << error << "\n\n";
        }
        printSimUsage(cerr);
        return error == "help" ? 0 : 1;
    }

    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);

    try {
        printRunInfo(cout);
        printSimConfig(cout, config);

        filesystem::create_directories(config.out_dir);

        // --- set-up: everything is allocated here, never in the loop ---
        ItchFileReader reader(config.file);
        History history(reader);
        moldudp::Session session = moldudp::makeSession(config.session);

        PackerConfig packer_config;
        packer_config.max_messages_per_packet = config.max_msgs_per_packet;
        packer_config.timed = config.pacer.mode != PaceMode::Max;
        packer_config.batch_window_ns = config.batch_window_ns;
        packer_config.limit_messages = config.limit_messages;
        Packer packer(reader, session, packer_config, &history);

        Pacer pacer(config.pacer);
        FaultInjector faults(config.faults);
        bool use_faults = config.faults.any();

        SenderConfig sender_config;
        sender_config.group = config.group;
        sender_config.port = config.port;
        sender_config.interface_addr = config.iface_addr;
        sender_config.loop = config.multicast_loop;
        Sender sender(sender_config);
        cout << "send buffer:     " << sender.actualSendBuffer() << " bytes\n";

        RetransConfig retrans_config;
        retrans_config.bind_addr = config.iface_addr;
        retrans_config.port = config.retrans_port;
        retrans_config.max_per_request = config.retrans_max;
        retrans_config.delay_us = config.retrans_delay_us;
        retrans_config.apply_faults = config.retrans_faults;
        retrans_config.faults = config.faults;
        retrans_config.faults.seed = config.faults.seed + 1000;  // its own fault sequence
        retrans_config.core = config.retrans_core;
        RetransServer retrans(reader, history, session, retrans_config);
        retrans.start();  // must be up before the first packet goes out

        vector<SendTime> send_times;
        send_times.reserve(config.send_times_max);

        moldudp::PacketBuilder builder(config.max_msgs_per_packet);
        SimPacket packet;
        vector<SimPacket> to_send;
        vector<SimPacket> fault_out;
        to_send.reserve(256);
        fault_out.reserve(64);

        const size_t batch_size = pacer.isTimed() ? 1 : 64;
        const uint64_t heartbeat_ns = static_cast<uint64_t>(config.heartbeat_ms) * uint64_t{1'000'000};
        Counters counters;
        uint8_t control[moldudp::HEADER_SIZE];

        if (config.core >= 0) {
            cout << "pinned to core " << config.core << ": "
                 << (pinThreadToCore(config.core) ? "yes" : "no") << '\n';
        }

        // Sends everything in to_send, recording one send time per data packet.
        auto flushSends = [&]() -> bool {
            if (to_send.empty()) {
                return true;
            }
            uint64_t now = monotonicNs();
            for (const auto& p : to_send) {
                if (!p.control && send_times.size() < send_times.capacity()) {
                    send_times.push_back({p.sequence, now});
                }
                if (!p.control) {
                    counters.data_packets++;
                }
            }
            bool ok = sender.sendBatch(to_send);
            to_send.clear();
            return ok;
        };

        // Waits until `target`, sending a heartbeat whenever the line has been
        // quiet for heartbeat_ns, so receivers can spot a lost tail of a burst.
        // The heartbeat carries the next sequence the receiver should expect:
        // the first message of the packet we are waiting to send.
        uint64_t last_send_ns = monotonicNs();
        auto waitWithHeartbeats = [&](uint64_t target, uint64_t next_expected) {
            while (!g_stop && target > last_send_ns + heartbeat_ns) {
                pacer.waitUntil(last_send_ns + heartbeat_ns);
                moldudp::buildHeartbeat(control, session, next_expected);
                sender.send(control, moldudp::HEADER_SIZE);
                counters.heartbeats++;
                last_send_ns = monotonicNs();
            }
            pacer.waitUntil(target);
        };

        cout << "\nreplaying...\n";
        uint64_t start_ns = monotonicNs();
        bool started = false;
        bool send_failed = false;
        bool window_paused = false;
        // One past the last message actually sent. Usually the packer's next
        // sequence, but in window mode the packet that crosses the window end
        // has already been packed and is NOT sent.
        uint64_t end_sequence = 0;
        PacketInfo info;

        // --- main loop ---
        while (!g_stop && packer.next(builder, info)) {
            if (pacer.pastWindowEnd(info.first_timestamp)) {
                end_sequence = info.first_sequence;
                break;
            }

            history.publish(info.first_sequence + info.count - 1);

            // Window mode: the fast-forward has just ended. Pause so the
            // receiver can work through that burst before the timed part
            // starts; otherwise the window's first packets queue behind it.
            if (config.pacer.mode == PaceMode::Window && !window_paused &&
                info.first_timestamp >= config.pacer.window_start) {
                flushSends();
                cout << "fast-forward done at sequence " << info.first_sequence
                     << ", pausing " << config.window_pause_ms << " ms\n";
                this_thread::sleep_for(chrono::milliseconds(config.window_pause_ms));
                window_paused = true;
                last_send_ns = monotonicNs();
            }

            if (pacer.isTimed()) {
                if (!started) {
                    pacer.start(monotonicNs(), info.first_timestamp);
                    started = true;
                }
                uint64_t target = pacer.targetTime(info.first_timestamp, monotonicNs());
                if (target != 0) {
                    flushSends();
                    waitWithHeartbeats(target, info.first_sequence);
                }
            }

            packet.set(builder.data(), builder.size(), info.first_sequence, info.count, false);

            if (use_faults) {
                faults.process(packet, fault_out);
                to_send.insert(to_send.end(), fault_out.begin(), fault_out.end());
            } else {
                to_send.push_back(packet);
            }

            if (to_send.size() >= batch_size) {
                if (!flushSends()) {
                    send_failed = true;
                    break;
                }
                last_send_ns = monotonicNs();
            }
        }

        // --- end of the stream ---
        if (use_faults) {
            faults.flush(fault_out);
            to_send.insert(to_send.end(), fault_out.begin(), fault_out.end());
        }
        flushSends();

        double seconds = static_cast<double>(monotonicNs() - start_ns) / 1e9;

        if (packer.failed()) {
            cerr << "ERROR in file: " << packer.error() << '\n';
        }
        if (send_failed) {
            cerr << "ERROR sending: " << sender.lastError() << '\n';
        }

        if (end_sequence == 0) {
            end_sequence = packer.nextSequence();
        }
        const uint64_t messages_sent = end_sequence - 1;

        // End of session, three times a few ms apart in case one is lost.
        for (int i = 0; i < 3; ++i) {
            moldudp::buildEndOfSession(control, session, end_sequence);
            sender.send(control, moldudp::HEADER_SIZE);
            this_thread::sleep_for(chrono::milliseconds(5));
        }

        cout << "end of session sent; retransmission server lingers for "
             << config.linger_s << " s (Ctrl+C to skip)\n";
        for (int i = 0; i < config.linger_s * 10 && !g_stop; ++i) {
            this_thread::sleep_for(chrono::milliseconds(100));
        }
        retrans.stop();

        // --- output files ---
        {
            ofstream out(config.out_dir + "/send_times.bin", ios::binary);
            out.write(reinterpret_cast<const char*>(send_times.data()),
                      static_cast<streamsize>(send_times.size() * sizeof(SendTime)));
        }
        faults.writeLog(config.out_dir + "/faults.csv");

        ostringstream summary;
        printSimConfig(summary, config);
        summary << "\nmessages sent:   " << messages_sent << '\n'
                << "next sequence:   " << end_sequence << '\n'
                << "data packets:    " << counters.data_packets << '\n'
                << "socket packets:  " << sender.packetsSent() << '\n'
                << "bytes:           " << sender.bytesSent() << '\n'
                << "dropped:         " << faults.dropped() << '\n'
                << "duplicated:      " << faults.duplicated() << '\n'
                << "reordered:       " << faults.reordered() << '\n'
                << "heartbeats:      " << counters.heartbeats << '\n'
                << "send retries:    " << sender.retries() << '\n'
                << "late packets:    " << pacer.latePackets()
                << " (max " << pacer.maxLatenessNs() / 1000 << " us late)\n"
                << "retrans:         " << retrans.requests() << " requests, "
                << retrans.rejected() << " rejected, " << retrans.messagesResent()
                << " messages resent in " << retrans.packetsSent() << " packets\n"
                << "send times kept: " << send_times.size() << '\n'
                << "elapsed:         " << seconds << " s\n"
                << "rate:            " << static_cast<double>(messages_sent) / seconds / 1e6
                << " M msgs/s, " << static_cast<double>(sender.packetsSent()) / seconds / 1e6
                << " M packets/s, " << static_cast<double>(sender.bytesSent()) / seconds / 1e6
                << " MB/s\n";

        cout << '\n' << summary.str();
        ofstream(config.out_dir + "/summary.txt") << summary.str();

        return (packer.failed() || send_failed) ? 1 : 0;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
