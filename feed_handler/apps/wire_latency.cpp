// wire_latency: end-to-end latency, from the simulator's send() to the
// feed handler's book update (T4 - T0).
//
// Inputs (both written at the end of a run, both use monotonicNs(), so the
// simulator and the feed handler must run on the SAME machine):
//   send_times.bin  from exch_sim --out DIR       (first sequence of each packet, send ns)
//   e2e.bin         from feed_handler --e2e-file  (sampled sequence, book-done ns)
//
// For each feed handler sample with sequence s, the packet that carried s is
// the last send record with first_sequence <= s. latency = book_done - send.
//
// Usage: ./wire_latency <send_times.bin> <e2e.bin> [--csv out.csv]

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "common/latency_recorder.h"

using namespace std;

struct Record {
    uint64_t sequence;
    uint64_t time_ns;
};

vector<Record> load(const string& path) {
    ifstream in(path, ios::binary | ios::ate);
    if (!in) {
        throw runtime_error("cannot open " + path);
    }
    auto bytes = static_cast<size_t>(in.tellg());
    vector<Record> records(bytes / sizeof(Record));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(records.data()), static_cast<streamsize>(records.size() * sizeof(Record)));
    return records;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        cerr << "Usage: ./wire_latency <send_times.bin> <e2e.bin> [--csv out.csv]" << endl;
        return 1;
    }

    try {
        vector<Record> sends = load(argv[1]);
        vector<Record> books = load(argv[2]);
        string csv = (argc > 4 && string(argv[3]) == "--csv") ? argv[4] : "";

        // Faults can send a packet twice or out of order: keep the FIRST send
        // of each packet and sort by sequence for the binary search.
        sort(sends.begin(), sends.end(), [](const Record& a, const Record& b) {
            return a.sequence != b.sequence ? a.sequence < b.sequence : a.time_ns < b.time_ns;
        });
        sends.erase(unique(sends.begin(), sends.end(),
                           [](const Record& a, const Record& b) { return a.sequence == b.sequence; }),
                    sends.end());

        LatencyRecorder recorder(books.size() + 1);
        uint64_t unmatched = 0;
        uint64_t negative = 0;

        for (const Record& b : books) {
            // Last send record with sequence <= b.sequence
            auto it = upper_bound(sends.begin(), sends.end(), b.sequence,
                                  [](uint64_t seq, const Record& r) { return seq < r.sequence; });
            if (it == sends.begin()) {
                unmatched++;
                continue;
            }
            --it;

            if (b.time_ns < it->time_ns) {
                negative++;  // clocks from different machines? must be the same host
                continue;
            }
            recorder.record(b.time_ns - it->time_ns);
        }

        if (!csv.empty()) {
            recorder.writeCsv(csv);
        }

        cout << "send records:    " << sends.size() << '\n'
             << "book samples:    " << books.size() << '\n'
             << "unmatched:       " << unmatched << '\n'
             << "negative:        " << negative << '\n';

        LatencyRecorder::printSummary(cout, "wire->book", recorder.summarize(), nullptr);
        cout << "(samples from retransmitted messages include the recovery time)\n";
        return 0;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
