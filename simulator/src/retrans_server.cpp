#include "retrans_server.h"

#include <arpa/inet.h>
#include <chrono>
#include <string>

#include "common/cpu_utils.h"
#include "moldudp/request.h"

RetransServer::RetransServer(const ItchFileReader& reader, const History& history,
                             const moldudp::Session& session, const RetransConfig& config)
    : reader_(reader),
      history_(history),
      session_(session),
      config_(config),
      faults_(config.faults) {
    socket_.setReuseAddress();
    socket_.bind(makeAddress(config.bind_addr, config.port));

    // Wake up every 100 ms even without requests, to check if we should stop.
    socket_.setReceiveTimeoutMs(100);

    fault_out_.reserve(16);
}

RetransServer::~RetransServer() {
    stop();
}

uint16_t RetransServer::port() const {
    return ntohs(socket_.localAddress().sin_port);
}

void RetransServer::start() {
    running_ = true;
    thread_ = std::thread([this] { run(); });
}

void RetransServer::stop() {
    running_ = false;
    if (thread_.joinable()) {
        thread_.join();
    }
}

void RetransServer::run() {
    if (config_.core >= 0) {
        pinThreadToCore(config_.core);
    }

    uint8_t buffer[64];

    while (running_.load()) {
        sockaddr_in from {};
        long n = socket_.receiveFrom(buffer, sizeof(buffer), &from);
        if (n < 0) {
            continue;  // timeout (or EINTR): check running_ and wait again
        }

        requests_++;

        moldudp::Request request;
        if (!moldudp::decodeRequest(buffer, static_cast<std::size_t>(n), request) ||
            request.session != session_ || request.count == 0) {
            rejected_++;
            continue;
        }

        // Never resend what hasn't been published yet.
        uint64_t highest = history_.highestSequence();
        if (request.sequence == 0 || request.sequence > highest) {
            rejected_++;
            continue;
        }

        uint64_t count = request.count;
        if (count > config_.max_per_request) {
            count = config_.max_per_request;
        }
        if (request.sequence + count - 1 > highest) {
            count = highest - request.sequence + 1;
        }

        if (config_.delay_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(config_.delay_us));
        }

        answer(request.sequence, static_cast<uint16_t>(count), from);
    }
}

// Rebuilds messages [sequence, sequence + count) from the file and sends them.
void RetransServer::answer(uint64_t sequence, uint16_t count, const sockaddr_in& to) {
    uint64_t offset = 0;
    if (!history_.find(sequence, offset)) {
        rejected_++;
        return;
    }

    builder_.reset(session_, sequence);
    uint64_t next = sequence;
    const uint64_t end = sequence + count;

    while (next < end) {
        const uint8_t* message = nullptr;
        uint16_t length = 0;
        std::string error;

        if (!reader_.readMessage(offset, message, length, error)) {
            break;
        }

        if (!builder_.tryAppend(message, length)) {
            // Packet full: send it and start the next one at this message.
            sendReply(to);
            builder_.reset(session_, next);
            builder_.tryAppend(message, length);
        }

        offset += 2 + length;
        ++next;
        messages_resent_++;
    }

    if (builder_.messageCount() > 0) {
        sendReply(to);
    }
}

void RetransServer::sendReply(const sockaddr_in& to) {
    builder_.finish();

    if (!config_.apply_faults) {
        socket_.sendTo(builder_.data(), builder_.size(), to);
        packets_sent_++;
        return;
    }

    SimPacket packet;
    packet.set(builder_.data(), builder_.size(), builder_.firstSequence(),
               builder_.messageCount(), false);
    faults_.process(packet, fault_out_);

    for (const auto& p : fault_out_) {
        socket_.sendTo(p.bytes.data(), p.size, to);
        packets_sent_++;
    }
}
