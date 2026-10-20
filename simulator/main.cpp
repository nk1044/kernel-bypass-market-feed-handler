#include <iostream>
#include <fstream>
#include <cstdint>
#include <vector>
#include <iomanip>
#include <sstream>
#include <array>
#include <chrono>
#include <algorithm>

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

char getMsgType(const uint8_t* msg){
    return static_cast<char>(msg[0]);
}

uint16_t getMsgLocate(const uint8_t* msg){
    return (static_cast<uint16_t>(msg[1]) << 8) | msg[2];
}

uint16_t getMsgTracking(const uint8_t* msg){
    return (static_cast<uint16_t>(msg[3]) << 8) | msg[4];
}

uint64_t getMsgTimeStamp(const uint8_t* msg){
    uint64_t timestamp = 0;
    for(int i = 0; i < 6; i++){
        timestamp = (timestamp << 8) | msg[i + 5];
    }
    return timestamp;
}

void printHeader(const uint8_t* msg){
    char type = getMsgType(msg);
    uint16_t locate = getMsgLocate(msg);
    uint16_t tracking = getMsgTracking(msg);
    uint64_t timestamp = getMsgTimeStamp(msg);
    cout << type << " " << locate << " " << tracking << " "
         << formatTimeStamp(timestamp);
}

int main(int argc, char* argv[]) {

    if(argc < 2){
        cerr << "Usage: ./a.out <Data Path>" << endl;
        return 1;
    }

    const string data_path = argv[1];

    cout << "Data Path: " << data_path << endl;

    ifstream file(data_path, ios::binary);

    if(!file){
        cerr << "Failed to open file\n";
        return 1;
    }

    uint64_t total_n_msg = 0;
    uint64_t total_bytes = 0;
    array<uint64_t, 256> freq{};
    uint64_t first_timestamp = 0;
    uint64_t last_timestamp = 0;

    const size_t CHUNK_SIZE = 4 * 1024 * 1024;
    vector<uint8_t> buffer(CHUNK_SIZE + 65537);
    size_t available = 0;
    size_t pos = 0;

    auto start = chrono::steady_clock::now();

    while(true){

        if(available - pos < 2){
            size_t remaining = available - pos;
            if(remaining > 0) memmove(buffer.data(), buffer.data() + pos, remaining);
            file.read(reinterpret_cast<char*>(buffer.data() + remaining), CHUNK_SIZE);
            size_t bytes_read = static_cast<size_t>(file.gcount());
            available = remaining + bytes_read;
            pos = 0;
            if(available < 2) break;
        }

        uint16_t len = (static_cast<uint16_t>(buffer[pos]) << 8) | buffer[pos + 1];

        if(len == 0) break;

        size_t msg_size = 2 + len;

        while(available - pos < msg_size){
            size_t remaining = available - pos;
            if(remaining > 0) memmove(buffer.data(), buffer.data() + pos, remaining);
            pos = 0;
            available = remaining;
            size_t need = max(CHUNK_SIZE, msg_size - available);
            file.read(reinterpret_cast<char*>(buffer.data() + available), need);
            size_t bytes_read = static_cast<size_t>(file.gcount());
            available += bytes_read;
            if(available < msg_size){
                cerr << "Incomplete message at end of file\n";
                break;
            }
        }

        if(available < msg_size) break;
        const uint8_t* i_msg = buffer.data() + pos + 2;
        uint64_t curr_timestamp = getMsgTimeStamp(i_msg);

        if(first_timestamp == 0) first_timestamp = curr_timestamp;
        last_timestamp = curr_timestamp;
        total_bytes += msg_size;
        total_n_msg++;
        freq[static_cast<uint8_t>(getMsgType(i_msg))]++;
        
        pos += msg_size;
    }

    auto end = chrono::steady_clock::now();

    double elapsed_seconds =
        chrono::duration<double>(end - start).count();

    cout << "Size: " << total_bytes << endl;
    cout << "Total no of Messages: " << total_n_msg << endl;

    for(int t = 0; t < 256; t++){
        if(freq[t] > 0)
            cout << "Type: " << static_cast<char>(t)
                 << " : " << freq[t] << endl;
    }

    cout << fixed << setprecision(3);
    cout << "Time Taken: " << elapsed_seconds << " seconds" << endl;
    cout << "Messages/Second: "
         << (elapsed_seconds > 0 ? total_n_msg / elapsed_seconds : 0)
         << endl;
    cout << "First TimeStamp: " << formatTimeStamp(first_timestamp) << endl;
    cout << "Last TimeStamp: " << formatTimeStamp(last_timestamp) << endl;

    return 0;
}