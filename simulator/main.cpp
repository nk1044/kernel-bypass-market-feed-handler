#include <iostream>
#include <fstream>
#include <cstdint>
#include <vector>
#include <iomanip>
#include <sstream>
#include <map>
#include <chrono>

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

char getMsgType(vector<uint8_t>&msg){
    return static_cast<char>(msg[0]);
}
uint16_t getMsgLocate(vector<uint8_t>&msg){
    return static_cast<uint16_t>(msg[1])<<8 | msg[2];
}
uint16_t getMsgTracking(vector<uint8_t>&msg){
    return (static_cast<uint16_t>(msg[3])<<8) | msg[4];
}
uint64_t getMsgTimeStamp(vector<uint8_t>&msg){
    uint64_t timestamp = 0;
    for(int i=0;i<6;i++){
        timestamp = (timestamp << 8) | msg[i+5];
    }
    return timestamp;
}


void printHeader(vector<uint8_t>&msg){
    char type = getMsgType(msg);
    uint16_t locate = getMsgLocate(msg);
    uint16_t tracking = getMsgTracking(msg);
    uint64_t timestamp = getMsgTimeStamp(msg);
    cout<<type<<" "<<locate<<" "<<tracking<<" "<<formatTimeStamp(timestamp);
}

uint16_t getMsgLen(ifstream& file) {
    unsigned char b1, b2;
    if (!file.get(reinterpret_cast<char&>(b1)) ||
        !file.get(reinterpret_cast<char&>(b2))) {
        return 0;
    }
    return (static_cast<uint16_t>(b1) << 8) | b2;
}

vector<uint8_t> readMsg(ifstream& file, uint16_t len) {
    vector<uint8_t> bytes;
    unsigned char byte;
    while (len > 0 && file.get(reinterpret_cast<char&>(byte))) {
        bytes.push_back(byte);
        --len;
    }
    return bytes;
}

int main(int argc, char* argv[]) {

    if(argc < 2){
        cerr << "Usage: ./a.out <Data Path>"<<endl;
        return 1;
    }

    const string data_path = argv[1]; // "./data/12302019.NASDAQ_ITCH50"; 

    cout<<"Data Path: "<<data_path<<endl;

    ifstream file(data_path, ios::binary);

    if(!file){
        cerr << "Failed to open file\n";
        return 1;
    }
    uint64_t total_n_msg=0;
    uint64_t total_bytes=0;
    map<char, uint64_t>freq;
    uint64_t first_timestamp, last_timestamp;

    auto start = chrono::steady_clock::now();

    while (true) {
        uint16_t len = getMsgLen(file);
        if (len == 0) break;

        vector<uint8_t> i_msg = readMsg(file, len);

        total_bytes += 2 + len;
        total_n_msg++;
        freq[getMsgType(i_msg)]++;
    }

    auto end = chrono::steady_clock::now();

    double elapsed_seconds = chrono::duration<double>(end - start).count();

    cout << "Size: " << total_bytes << endl;
    cout << "Total no of Messages: " << total_n_msg << endl;

    for(auto [t, c] : freq) cout << "Type: " << t << " : " << c << endl;

    cout << fixed << setprecision(3);
    cout << "Time Taken: " << elapsed_seconds << " seconds" << endl;
    cout << "Messages/Second: " << (elapsed_seconds > 0 ? total_n_msg / elapsed_seconds : 0) << endl;
    return 0;
}