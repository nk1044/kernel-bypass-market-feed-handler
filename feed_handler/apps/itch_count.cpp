// itch_count: walks an ITCH file, counts messages per type and checks framing.
//
// Every message also goes through the ITCH parser, which checks that each
// message has the right fixed length for its type.

#include <iostream>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <array>
#include <chrono>
#include <string>

#include "common/byte_order.h"
#include "common/itch_file_reader.h"
#include "itch/itch_parser.h"

using namespace std;

string formatTimeStamp(uint64_t timestamp) {
    uint64_t seconds = timestamp / 1'000'000'000;
    uint64_t H = seconds / 3600;
    uint64_t M = (seconds / 60) % 60;
    uint64_t S = seconds % 60;
    uint64_t NS = timestamp % 1'000'000'000;

    ostringstream oss;
    oss << setfill('0')
        << setw(2) << H << ":"
        << setw(2) << M << ":"
        << setw(2) << S << "."
        << setw(9) << NS;

    return oss.str();
}

char getMsgType(const uint8_t* msg) {
    return static_cast<char>(msg[0]);
}

uint64_t getMsgTimeStamp(const uint8_t* msg) {
    return read_be48(msg + 5);
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cerr << "Usage: ./itch_count <Data Path>" << endl;
        return 1;
    }

    const string data_path = argv[1];

    cout << "Data Path: " << data_path << endl;

    try {
        ItchFileReader reader(data_path);

        const size_t file_size = reader.size();

        if (file_size == 0) {
            cout << "Empty file" << endl;
            return 0;
        }

        uint64_t total_n_msg = 0;
        uint64_t total_bytes = 0;
        array<uint64_t, 256> freq{};
        uint64_t first_timestamp = 0;
        uint64_t last_timestamp = 0;
        uint64_t bad_length = 0;
        uint64_t unknown_type = 0;
        itch::NullHandler handler;

        auto start = chrono::steady_clock::now();

        while (total_bytes < file_size) {
            const uint8_t* i_msg = nullptr;
            uint16_t len = 0;
            string error;

            if (!reader.readMessage(total_bytes, i_msg, len, error)) {
                cerr << "ERROR: " << error << endl;
                break;
            }

            itch::ParseStatus status = itch::parseMessage(i_msg, len, handler);
            if (status == itch::ParseStatus::BadLength) {
                bad_length++;
            } else if (status == itch::ParseStatus::UnknownType) {
                unknown_type++;
            }

            uint64_t curr_timestamp = getMsgTimeStamp(i_msg);

            if (total_n_msg == 0) first_timestamp = curr_timestamp;
            last_timestamp = curr_timestamp;
            total_bytes += 2 + len;
            total_n_msg++;
            freq[static_cast<uint8_t>(getMsgType(i_msg))]++;
        }

        auto end = chrono::steady_clock::now();

        double elapsed_seconds = chrono::duration<double>(end - start).count();

        if (total_bytes == file_size) {
            cout << "File validation: OK" << endl;
        } else {
            cerr << "ERROR: File size mismatch. Processed "
                 << total_bytes << " bytes out of "
                 << file_size << " bytes. Offset: "
                 << total_bytes << endl;
        }

        cout << "Size: " << total_bytes << endl;
        cout << "File Size: " << file_size << endl;
        cout << "Total no of Messages: " << total_n_msg << endl;
        cout << "Bad lengths: " << bad_length << endl;
        cout << "Unknown types: " << unknown_type << endl;

        for (size_t t = 0; t < freq.size(); t++) {
            if (freq[t] > 0) {
                cout << "Type: " << static_cast<char>(t)
                     << " : " << freq[t] << endl;
            }
        }

        cout << fixed << setprecision(3);
        cout << "Time Taken: " << elapsed_seconds << " seconds" << endl;
        cout << "Messages/Second: "
             << (elapsed_seconds > 0
                     ? static_cast<double>(total_n_msg) / elapsed_seconds
                     : 0)
             << endl;

        cout << "First TimeStamp: "
             << formatTimeStamp(first_timestamp) << endl;
        cout << "Last TimeStamp: "
             << formatTimeStamp(last_timestamp) << endl;

        bool ok = total_bytes == file_size && bad_length == 0 && unknown_type == 0;
        return ok ? 0 : 1;

    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
