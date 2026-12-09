// itch_replay: file -> ITCH parser -> fast order book, as fast as possible.
//
// Reports throughput (messages/s) and the latency of parse + book update per
// message. This is the file-based baseline: the network feed handler uses the
// same parser and book, so its results can be compared against this.
//
// Usage: ./itch_replay <itch file> [options]
//   --limit N            stop after N messages
//   --warmup N           don't record latency for the first N messages (default 1,000,000)
//   --sample-every N     record 1 of every N latencies (default 1)
//   --csv PATH           write the raw latency samples (in ns) to a CSV file
//   --snapshot-at N      after message N, write a book snapshot
//   --snapshot-file PATH where to write it (default snapshot.txt)
//   --depth D            snapshot depth (default 5)
//   --core C             pin to CPU core C (Linux only)

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "book/fast_book.h"
#include "book/snapshot.h"
#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/itch_file_reader.h"
#include "common/latency_recorder.h"
#include "itch/itch_parser.h"

using namespace std;

struct Options {
    string path;
    uint64_t limit = UINT64_MAX;
    uint64_t warmup = 1'000'000;
    uint32_t sample_every = 1;
    string csv;
    uint64_t snapshot_at = 0;
    string snapshot_file = "snapshot.txt";
    size_t depth = 5;
    int core = -1;
};

bool parseOptions(int argc, char* argv[], Options& opt) {
    if (argc < 2) {
        return false;
    }
    opt.path = argv[1];

    for (int i = 2; i < argc; ++i) {
        string arg = argv[i];
        bool has_value = i + 1 < argc;

        if (arg == "--limit" && has_value) {
            opt.limit = stoull(argv[++i]);
        } else if (arg == "--warmup" && has_value) {
            opt.warmup = stoull(argv[++i]);
        } else if (arg == "--sample-every" && has_value) {
            opt.sample_every = static_cast<uint32_t>(stoul(argv[++i]));
        } else if (arg == "--csv" && has_value) {
            opt.csv = argv[++i];
        } else if (arg == "--snapshot-at" && has_value) {
            opt.snapshot_at = stoull(argv[++i]);
        } else if (arg == "--snapshot-file" && has_value) {
            opt.snapshot_file = argv[++i];
        } else if (arg == "--depth" && has_value) {
            opt.depth = stoul(argv[++i]);
        } else if (arg == "--core" && has_value) {
            opt.core = stoi(argv[++i]);
        } else {
            cerr << "Unknown or incomplete option: " << arg << endl;
            return false;
        }
    }
    return true;
}

int main(int argc, char* argv[]) {
    Options opt;
    if (!parseOptions(argc, argv, opt)) {
        cerr << "Usage: ./itch_replay <itch file> [--limit N] [--warmup N] [--sample-every N]\n"
                "       [--csv PATH] [--snapshot-at N] [--snapshot-file PATH] [--depth D] [--core C]"
             << endl;
        return 1;
    }

    try {
        printRunInfo(cout);

        if (opt.core >= 0) {
            cout << "pinned to core " << opt.core << ": "
                 << (pinThreadToCore(opt.core) ? "yes" : "no") << '\n';
        }

        ItchFileReader reader(opt.path);
        book::FastBook book(book::FastBook::DEFAULT_MAX_ORDERS);

        // Room for every sample we could keep (capped at 300M).
        uint64_t max_samples = reader.size() / 12 / opt.sample_every + 1;
        if (max_samples > 300'000'000) {
            max_samples = 300'000'000;
        }
        LatencyRecorder recorder(max_samples, opt.sample_every);

        // Touch every page of the file once, so page faults don't show up as
        // latency spikes in the timed loop.
        uint64_t checksum = 0;
        for (size_t i = 0; i < reader.size(); i += 4096) {
            checksum += reader.data()[i];
        }

        uint64_t offset = 0;
        uint64_t count = 0;
        uint64_t errors = 0;
        uint64_t start_ns = monotonicNs();

        while (offset < reader.size() && count < opt.limit) {
            const uint8_t* msg = nullptr;
            uint16_t len = 0;
            string error;

            if (!reader.readMessage(offset, msg, len, error)) {
                cerr << "ERROR: " << error << endl;
                return 1;
            }

            uint64_t t0 = readCounter();
            itch::ParseStatus status = itch::parseMessage(msg, len, book);
            uint64_t t1 = readCounter();

            if (status != itch::ParseStatus::Ok) {
                errors++;
            }

            offset += 2 + len;
            count++;

            if (count > opt.warmup) {
                recorder.record(t1 - t0);
            }

            if (count == opt.snapshot_at) {
                ofstream out(opt.snapshot_file);
                book::writeSnapshot(book, out, opt.depth);
                cout << "snapshot after message " << count << " -> " << opt.snapshot_file << '\n';
            }
        }

        double seconds = static_cast<double>(monotonicNs() - start_ns) / 1e9;

        if (!opt.csv.empty()) {
            // Convert to ns in place by writing a second recorder would cost
            // memory; instead write ticks and the tick rate in the header line.
            if (recorder.writeCsv(opt.csv)) {
                cout << "latency samples (ticks) -> " << opt.csv
                     << "  [1 tick = " << 1e9 / counterTicksPerSecond() << " ns]\n";
            }
        }

        auto summary = recorder.summarize();

        cout << "\nmessages:        " << count << '\n'
             << "parse errors:    " << errors << '\n'
             << "time:            " << seconds << " s\n"
             << "throughput:      " << static_cast<double>(count) / seconds / 1e6 << " M msgs/s\n"
             << "peak-free check: pool full " << book.poolFull()
             << ", level growths " << book.levelGrowths() << '\n'
             << "unknown orders:  " << book.stats().unknown_order << '\n'
             << "(page checksum " << (checksum & 0xFF) << ")\n\n";

        LatencyRecorder::printSummary(cout, "parse+book", summary, ticksToNs);

        if (counterTicksPerSecond() < 100e6) {
            cout << "note: counter ticks every " << 1e9 / counterTicksPerSecond()
                 << " ns, too coarse for single messages; trust the throughput number.\n";
        }
        return errors == 0 ? 0 : 1;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
