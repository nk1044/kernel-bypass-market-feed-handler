#include <iostream>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <array>
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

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
        cerr << "Usage: ./market_feed_handler <Data Path>" << endl;
        return 1;
    }

    const string data_path = argv[1];

    cout << "Data Path: " << data_path << endl;

    int fd = open(data_path.c_str(), O_RDONLY);

    if(fd == -1){
        cerr << "Failed to open file\n";
        return 1;
    }

    struct stat st;

    if(fstat(fd, &st) == -1){
        cerr << "Failed to get file size\n";
        close(fd);
        return 1;
    }

    uint64_t file_size = static_cast<uint64_t>(st.st_size);

    if(file_size == 0){
        cout << "Empty file\n";
        close(fd);
        return 0;
    }

    const uint8_t* data = static_cast<const uint8_t*>(
        mmap(nullptr, file_size, PROT_READ, MAP_PRIVATE, fd, 0)
    );

    if(data == MAP_FAILED){
        cerr << "Failed to map file\n";
        close(fd);
        return 1;
    }

    madvise(const_cast<uint8_t*>(data), file_size, MADV_SEQUENTIAL);

    uint64_t total_n_msg = 0;
    uint64_t total_bytes = 0;
    array<uint64_t, 256> freq{};
    uint64_t first_timestamp = 0;
    uint64_t last_timestamp = 0;

    auto start = chrono::steady_clock::now();

    while(total_bytes < file_size){

        uint64_t remaining = file_size - total_bytes;

        if(remaining < 2){
            cerr << "ERROR: Incomplete message length at offset "
                 << total_bytes << endl;
            break;
        }

        uint16_t len = (static_cast<uint16_t>(data[total_bytes]) << 8)
                     | data[total_bytes + 1];

        if(len == 0){
            cerr << "ERROR: Invalid message length 0 at offset "
                 << total_bytes << endl;
            break;
        }

        uint64_t msg_size = 2 + len;

        if(remaining < msg_size){
            cerr << "ERROR: Incomplete message at offset "
                 << total_bytes << endl;
            break;
        }

        const uint8_t* i_msg = data + total_bytes + 2;

        // The timestamp parser reads through i_msg[10].
        if(len < 11){
            cerr << "ERROR: Message too short for timestamp at offset "
                 << total_bytes << endl;
            break;
        }

        uint64_t curr_timestamp = getMsgTimeStamp(i_msg);

        if(total_n_msg == 0)
            first_timestamp = curr_timestamp;

        last_timestamp = curr_timestamp;

        total_bytes += msg_size;
        total_n_msg++;
        freq[static_cast<uint8_t>(getMsgType(i_msg))]++;
    }

    auto end = chrono::steady_clock::now();

    double elapsed_seconds =
        chrono::duration<double>(end - start).count();

    if(total_bytes == file_size){
        cout << "File validation: OK" << endl;
    }
    else{
        cerr << "ERROR: File size mismatch. Processed "
             << total_bytes << " bytes out of "
             << file_size << " bytes. Offset: "
             << total_bytes << endl;
    }

    cout << "Size: " << total_bytes << endl;
    cout << "File Size: " << file_size << endl;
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

    munmap(const_cast<uint8_t*>(data), file_size);
    close(fd);

    return 0;
}