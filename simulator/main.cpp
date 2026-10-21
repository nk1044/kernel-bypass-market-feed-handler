#include <iostream>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <array>
#include <chrono>
#include <string>
#include <system_error>

#include "common/byte_order.h"
#include "common/itch_file_reader.h"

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

uint16_t getMsgLocate(const uint8_t* msg) {
    return read_be16(msg + 1);
}

uint16_t getMsgTracking(const uint8_t* msg) {
    return read_be16(msg + 3);
}

uint64_t getMsgTimeStamp(const uint8_t* msg) {
    return read_be48(msg + 5);
}

void printHeader(const uint8_t* msg) {
    char type = getMsgType(msg);
    uint16_t locate = getMsgLocate(msg);
    uint16_t tracking = getMsgTracking(msg);
    uint64_t timestamp = getMsgTimeStamp(msg);

    cout << type << " " << locate << " " << tracking << " "
         << formatTimeStamp(timestamp);
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cerr << "Usage: ./market_feed_handler <Data Path>" << endl;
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

        auto start = chrono::steady_clock::now();

        while (total_bytes < file_size) {
            const uint8_t* i_msg = nullptr;
            uint16_t len = 0;
            string error;

            if (!reader.readMessage(total_bytes, i_msg, len, error)) {
                cerr << "ERROR: " << error << endl;
                break;
            }

            uint64_t curr_timestamp = getMsgTimeStamp(i_msg);

            if(total_n_msg == 0) first_timestamp = curr_timestamp;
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

        for (int t = 0; t < 256; t++) {
            if (freq[t] > 0) {
                cout << "Type: " << static_cast<char>(t)
                     << " : " << freq[t] << endl;
            }
        }

        cout << fixed << setprecision(3);
        cout << "Time Taken: " << elapsed_seconds << " seconds" << endl;
        cout << "Messages/Second: "
             << (elapsed_seconds > 0
                     ? total_n_msg / elapsed_seconds
                     : 0)
             << endl;

        cout << "First TimeStamp: "
             << formatTimeStamp(first_timestamp) << endl;
        cout << "Last TimeStamp: "
             << formatTimeStamp(last_timestamp) << endl;

        return total_bytes == file_size ? 0 : 1;

    } catch (const system_error& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << endl;
        return 1;
    }
}
