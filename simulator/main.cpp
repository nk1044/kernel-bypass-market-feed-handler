#include <iostream>
#include <fstream>
#include <cstdint>
#include <vector>
#include <iomanip>

using namespace std;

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

    if (argc < 2) {
        cerr << "Usage: ./a.out Data Path\n";
        return 1;
    }

    const string data_path = argv[1]; // "./data/12302019.NASDAQ_ITCH50"; 
    uint16_t n_msg = stoi(argv[2]); // 10

    cout<<data_path<<endl;
    cout<<n_msg<<endl;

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
        for(uint8_t& b:i_msg)cout<<hex<<setw(2)<<setfill('0')<<(int)b;
        cout<<endl;
    }

    return 0;
}