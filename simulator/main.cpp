#include <iostream>
#include <fstream>
#include <cstdint>
using namespace std;


uint16_t getMsgLen(ifstream& file) {
    unsigned char b1, b2;
    if (!file.get(reinterpret_cast<char&>(b1)) ||
        !file.get(reinterpret_cast<char&>(b2))) {
        return 0;
    }
    return (static_cast<uint16_t>(b1) << 8) | b2;
}

void readMsg(ifstream& file, uint16_t len) {
    unsigned char byte;
    while (len > 0 && file.get(reinterpret_cast<char&>(byte))) {
        if(byte >= 32 && byte <= 126) cout << static_cast<char>(byte);
        else cout << static_cast<int>(byte);
        --len;
    }
    cout <<endl;
}

int main(int argc, char* argv[]) {

    if (argc < 2) {
        cerr << "Usage: ./a.out Data Path\n";
        return 1;
    }

    const string data_path = argv[1]; // "./data/12302019.NASDAQ_ITCH50"; 
    ifstream file(data_path, ios::binary);

    if(!file){
        cerr << "Failed to open file\n";
        return 1;
    }

    uint16_t len = getMsgLen(file);
    cout << "len: " << len <<endl;

    readMsg(file, len);
    return 0;
}