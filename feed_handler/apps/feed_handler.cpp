// feed_handler: receives the MoldUDP64 / ITCH feed from the network and
// builds order books, through the receive path chosen with --path.
//
//   ./feed_handler --path blocking
//   ./feed_handler --path busypoll --threads 2 --core 2 --book-core 3
//   sudo ./feed_handler --path xdp --iface veth1 --core 2
//
// Prints throughput, recovery statistics and latency percentiles at the end.

#include <atomic>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/latency_recorder.h"
#include "pipeline/book_stage.h"
#include "pipeline/feed_config.h"
#include "pipeline/pipeline.h"
#include "pipeline/retrans_client.h"
#include "recv/socket_source.h"

#if defined(HAVE_XDP)
#include "recv/xdp_source.h"
#endif

using namespace std;

namespace {

atomic<bool> g_stop{false};

void onSignal(int) {
    g_stop = true;
}

// Runs the chosen threading model with any packet source, then prints results.
template <rx::PacketSource Source>
int runWith(Source& source, const FeedConfig& config) {
    BookStage stage(config);
    RetransClient client(config.iface_addr, config.retrans_addr, config.retrans_port);
    LatencyRecorder kernel_latency(config.max_samples / 4 + 1);
    recovery::GateStats gate;
    uint64_t ring_full_spins = 0;

    cout << "\nwaiting for packets (Ctrl+C to stop)...\n";
    uint64_t start_ns = monotonicNs();

    ReceiveStats stats = config.threads == 2
        ? runTwoThreads(source, stage, client, config, kernel_latency, gate, g_stop, ring_full_spins)
        : runSingleThread(source, stage, client, config, kernel_latency, gate, g_stop);

    double seconds = static_cast<double>(monotonicNs() - start_ns) / 1e9;
    const auto& book = stage.book();

    cout << "\n--- receive ---\n"
         << "packets:          " << stats.packets << " (+" << stats.retrans_packets << " retransmitted)\n"
         << "bad packets:      " << stats.bad_packets << '\n'
         << "wrong session:    " << stats.wrong_session << '\n'
         << "stopped by:       " << (stats.error ? "receive error"
                                     : stats.idle_timeout ? "idle timeout"
                                     : g_stop ? "signal" : "end of session") << '\n'
         << "\n--- recovery ---\n"
         << "delivered:        " << gate.delivered << " messages\n"
         << "gaps:             " << gate.gaps << '\n'
         << "duplicates:       " << gate.duplicates << " (overlaps " << gate.overlaps << ")\n"
         << "buffered packets: " << gate.buffered << '\n'
         << "requests:         " << gate.requests << " (timeouts " << gate.timeouts << ")\n"
         << "replies:          " << client.repliesReceived() << '\n'
         << "stale events:     " << gate.stale_events << " (" << gate.messages_lost << " messages lost)\n"
         << "book is:          " << (stage.stale() ? "STALE" : "good") << '\n'
         << "\n--- book ---\n"
         << "messages applied: " << stage.messages() << '\n'
         << "parse errors:     " << stage.parseErrors() << '\n'
         << "live orders:      " << book.liveOrders() << '\n'
         << "unknown orders:   " << book.stats().unknown_order << '\n';

    if (config.threads == 2) {
        cout << "ring full spins:  " << ring_full_spins << '\n';
    }

    // Sources with extra statistics (AF_XDP) print them too.
    if constexpr (requires { source.printStats(cout); }) {
        cout << "\n--- source ---\n";
        source.printStats(cout);
    }

    cout << "\n--- performance ---\n"
         << "elapsed:          " << seconds << " s\n"
         << "throughput:       " << static_cast<double>(stage.messages()) / seconds / 1e6 << " M msgs/s\n";

    // Write the raw samples first: summarize() sorts them in place.
    if (!config.csv.empty()) {
        stage.latency().writeCsv(config.csv, ticksToNs);
    }

    LatencyRecorder::printSummary(cout, "rx->book", stage.latency().summarize(), ticksToNs);
    if (kernel_latency.count() > 0) {
        LatencyRecorder::printSummary(cout, "kernel->user", kernel_latency.summarize(), nullptr);
    }

    if (!config.e2e_file.empty() && stage.writeE2e(config.e2e_file)) {
        cout << "book-done times:  " << stage.e2eSamples() << " samples -> " << config.e2e_file << '\n';
    }

    bool ok = !stats.error && stage.parseErrors() == 0 && !stage.stale();
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[]) {
    FeedConfig config;
    string error;

    if (!parseFeedConfig(vector<string>(argv + 1, argv + argc), config, error)) {
        if (error != "help") {
            cerr << "error: " << error << "\n\n";
        }
        printFeedUsage(cerr);
        return error == "help" ? 0 : 1;
    }

    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);

    try {
        printRunInfo(cout);
        printFeedConfig(cout, config);
        counterTicksPerSecond();  // calibrate before the timed part

        if (config.path == "xdp") {
#if defined(HAVE_XDP)
            rx::XdpSourceConfig xdp;
            xdp.interface = config.iface;
            xdp.queue = config.queue;
            xdp.native_mode = config.xdp_mode == "drv";
            xdp.zero_copy = config.zero_copy;
            xdp.group = config.group;
            xdp.port = config.port;
            xdp.bpf_object = config.bpf_object.empty()
                ? string(argv[0]).substr(0, string(argv[0]).find_last_of('/') + 1) + "feed_filter.bpf.o"
                : config.bpf_object;
            rx::XdpSource source(xdp);
            return runWith(source, config);
#else
            cerr << "error: this build has no AF_XDP support (needs Linux + libxdp + libbpf)\n";
            return 1;
#endif
        }

        rx::SocketSourceConfig socket;
        socket.group = config.group;
        socket.port = config.port;
        socket.interface_addr = config.iface_addr;
        socket.batch = config.batch;
        socket.receive_buffer = config.rcvbuf;
        socket.busy_poll_us = config.busy_poll_us;
        socket.kernel_timestamps = config.kernel_timestamps;

        if (config.path == "recvmmsg") {
            socket.mode = rx::SocketMode::Recvmmsg;
        } else if (config.path == "busypoll") {
            socket.mode = rx::SocketMode::BusyPoll;
        } else if (config.path == "kbusypoll") {
            socket.mode = rx::SocketMode::KernelBusyPoll;
        } else {
            socket.mode = rx::SocketMode::Blocking;
            socket.batch = 1;
        }

        rx::SocketSource source(socket);
        cout << "socket buffer:   " << source.actualReceiveBuffer() << " bytes\n";
        return runWith(source, config);

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
