#include <iostream>
#include <fstream>
#include <cstdint>
#include <vector>
#include <iomanip>
#include <sstream>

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
        << setw(2) << S << ":"
        << setw(9) << NS;

    return oss.str();
}

void printHeader(vector<uint8_t>&msg){
    char type = static_cast<char>(msg[0]);
    uint16_t locate = (static_cast<uint16_t>(msg[1])<<8) | msg[2];
    uint16_t tracking = (static_cast<uint16_t>(msg[3])<<8) | msg[4];
    uint64_t timestamp = 0;
    for(int i=0;i<6;i++){
        timestamp = (timestamp << 8) | msg[i+5];
    }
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

    if(argc < 3){
        cerr << "Usage: ./a.out <Data Path> <Message List length>"<<endl;
        return 1;
    }

    const string data_path = argv[1]; // "./data/12302019.NASDAQ_ITCH50"; 
    uint16_t n_msg = stoull(argv[2]); // 10

    cout<<"Message List length: "<<n_msg<<endl;
    cout<<"Data Path: "<<data_path<<endl;

    ifstream file(data_path, ios::binary);

    if(!file){
        cerr << "Failed to open file\n";
        return 1;
    }
    vector<vector<uint8_t>>msg_list;
    while(n_msg){
        uint16_t len = getMsgLen(file);
        vector<uint8_t>i_msg = readMsg(file, len);
        msg_list.push_back(i_msg);
        n_msg--;
    }
    for(vector<uint8_t>&i_msg:msg_list){
        // for(uint8_t& b:i_msg)cout<<hex<<setw(2)<<setfill('0')<<(int)b;
        printHeader(i_msg);
        cout<<endl;
    }

    return 0;
}