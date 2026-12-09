#include "pipeline/retrans_client.h"

#include "moldudp/request.h"

RetransClient::RetransClient(const std::string& local_addr, const std::string& server_addr,
                             uint16_t server_port)
    : server_(makeAddress(server_addr, server_port)) {
    socket_.bind(makeAddress(local_addr, 0));
    socket_.setNonBlocking();
    socket_.setReceiveBuffer(16 * 1024 * 1024);
}

void RetransClient::request(uint64_t first, uint16_t count) {
    moldudp::Request request;
    request.session = session_;
    request.sequence = first;
    request.count = count;

    uint8_t bytes[moldudp::REQUEST_SIZE];
    moldudp::encodeRequest(request, bytes);
    socket_.sendTo(bytes, sizeof(bytes), server_);
    requests_++;
}

std::size_t RetransClient::poll() {
    long n = socket_.receiveFrom(buffer_.data(), buffer_.size(), nullptr);
    if (n <= 0) {
        return 0;
    }
    replies_++;
    return static_cast<std::size_t>(n);
}
