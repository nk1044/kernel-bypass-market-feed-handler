#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "moldudp/moldudp64.h"

namespace recovery {

// Makes sure the book gets every message EXACTLY ONCE and IN ORDER, even when
// UDP loses, duplicates or reorders packets.
//
// For a packet holding messages [first, first + count):
//
//   first + count <= expected     duplicate (or late copy)  -> drop it
//   first <= expected             in order (maybe overlap)  -> deliver the new
//                                                              messages, then drain
//                                                              the reorder buffer
//   first >  expected             GAP                       -> copy the packet into
//                                                              the reorder buffer and
//                                                              request [expected, first)
//
// A heartbeat or end-of-session with sequence > expected also means a gap.
//
// If a request times out it is resent, up to max_retries times. After that
// (or if the reorder buffer fills up) the gate gives up on the missing range:
// it tells the sink the books are STALE, skips ahead and carries on.
//
// The gate does no I/O itself. It calls three methods on a Sink (a template
// parameter, so the calls inline):
//
//   void deliver(uint64_t sequence, const uint8_t* message, uint16_t length);
//   void requestRetransmission(uint64_t first, uint16_t count);
//   void onStale(uint64_t first_lost, uint64_t lost_count);
//
// Fast path cost (no gap): one comparison and one addition per packet.

enum class GateState { InSync, Recovering };

// The reorder buffer must hold every packet that arrives while we wait for
// a retransmission, INCLUDING retries: buffer_slots > packet rate x timeout x
// (max_retries + 1). At ~150k packets/s, 5 ms x 6 tries = ~4,500 packets, so
// 16,384 slots (~24 MB) leave room. A retransmission round trip on a LAN takes
// well under 1 ms, so 5 ms is already patient.
struct GateConfig {
    std::size_t buffer_slots = 16384;           // packets the reorder buffer can hold
    uint64_t request_timeout_ns = 5'000'000;    // 5 ms
    int max_retries = 5;
    uint16_t max_request = 1000;                // messages per request
};

struct GateStats {
    uint64_t packets = 0;
    uint64_t delivered = 0;      // messages passed to the book
    uint64_t duplicates = 0;     // whole packets already seen
    uint64_t overlaps = 0;       // packets partly already seen
    uint64_t gaps = 0;           // times a gap was detected
    uint64_t buffered = 0;       // packets copied into the reorder buffer
    uint64_t requests = 0;       // retransmission requests sent (incl. resends)
    uint64_t timeouts = 0;
    uint64_t stale_events = 0;
    uint64_t messages_lost = 0;  // skipped after giving up
    uint64_t heartbeats = 0;
};

template <typename Sink>
class SequenceGate {
public:
    explicit SequenceGate(Sink& sink, GateConfig config = {})
        : sink_(sink), config_(config), slots_(config.buffer_slots) {
        free_.reserve(slots_.size());
        used_.reserve(slots_.size());
        for (std::size_t i = slots_.size(); i > 0; --i) {
            free_.push_back(static_cast<uint32_t>(i - 1));
        }
    }

    // Handles one decoded packet. `data`/`size` are the raw packet bytes
    // (needed to copy it into the reorder buffer).
    void onPacket(const uint8_t* data, std::size_t size,
                  const moldudp::PacketView& view, uint64_t now_ns) {
        stats_.packets++;

        if (view.kind != moldudp::PacketKind::Data) {
            onControl(view, now_ns);
            return;
        }

        const uint64_t first = view.sequence;
        const uint64_t end = first + view.count;  // one past the last message

        if (end > known_end_) {
            known_end_ = end;
        }

        // --- fast path: exactly the next packet, nothing pending ---
        if (first == expected_ && state_ == GateState::InSync) [[likely]] {
            deliverFrom(view, 0);
            return;
        }

        if (end <= expected_) {
            stats_.duplicates++;
            return;
        }

        if (first <= expected_) {
            if (first < expected_) {
                stats_.overlaps++;
            }
            deliverFrom(view, expected_ - first);
            drain();
            checkGap(now_ns);
            return;
        }

        // --- gap: first > expected ---
        bufferPacket(data, size, first, view.count, now_ns);
        checkGap(now_ns);
    }

    // Call regularly from the receive loop. Costs one compare when in sync.
    void onTimer(uint64_t now_ns) {
        if (state_ != GateState::Recovering || !outstanding_ || now_ns < deadline_ns_) {
            return;
        }

        stats_.timeouts++;
        retries_++;

        if (retries_ > config_.max_retries) {
            giveUp(now_ns);
            return;
        }

        // Ask again, from where we are now (part of the reply may have arrived).
        sendRequest(expected_, missingCount(), now_ns);
    }

    GateState state() const { return state_; }
    uint64_t expected() const { return expected_; }
    bool ended() const { return ended_; }
    const GateStats& stats() const { return stats_; }
    std::size_t bufferedPackets() const { return used_.size(); }

    // End of session seen AND every message up to it delivered.
    bool finished() const { return ended_ && expected_ >= end_sequence_ && used_.empty(); }

private:
    struct Slot {
        uint64_t first = 0;
        uint16_t count = 0;
        uint16_t size = 0;
        std::array<uint8_t, moldudp::MAX_PACKET_SIZE> bytes {};
    };

    // Heartbeat / end of session: "the next message is view.sequence".
    void onControl(const moldudp::PacketView& view, uint64_t now_ns) {
        if (view.kind == moldudp::PacketKind::Heartbeat) {
            stats_.heartbeats++;
        } else {
            ended_ = true;
            end_sequence_ = view.sequence;
        }

        if (view.sequence > known_end_) {
            known_end_ = view.sequence;
        }
        checkGap(now_ns);
    }

    // Passes messages [first + skip, end) to the sink.
    void deliverFrom(const moldudp::PacketView& view, uint64_t skip) {
        std::size_t offset = 0;
        moldudp::MessageView message;
        uint64_t index = 0;

        while (view.next(offset, message)) {
            if (index >= skip) {
                sink_.deliver(expected_, message.data, message.length);
                expected_++;
                stats_.delivered++;
            }
            index++;
        }
    }

    void bufferPacket(const uint8_t* data, std::size_t size, uint64_t first,
                      uint16_t count, uint64_t now_ns) {
        // Already holding a packet that starts here (e.g. a duplicate)?
        for (uint32_t index : used_) {
            if (slots_[index].first == first) {
                stats_.duplicates++;
                return;
            }
        }

        if (free_.empty()) {
            // Buffer full: give up on the gap, then handle this packet again.
            giveUp(now_ns);
            moldudp::PacketView view;
            if (moldudp::decodePacket(data, size, view) == moldudp::DecodeStatus::Ok) {
                onPacket(data, size, view, now_ns);
            }
            return;
        }

        uint32_t index = free_.back();
        free_.pop_back();

        Slot& slot = slots_[index];
        slot.first = first;
        slot.count = count;
        slot.size = static_cast<uint16_t>(size);
        std::copy(data, data + size, slot.bytes.begin());

        used_.push_back(index);
        stats_.buffered++;
    }

    // Delivers buffered packets for as long as one continues the stream.
    void drain() {
        bool progress = true;

        while (progress && !used_.empty()) {
            progress = false;

            for (std::size_t i = 0; i < used_.size(); ++i) {
                Slot& slot = slots_[used_[i]];

                if (slot.first > expected_) {
                    continue;  // still a hole before it
                }

                if (slot.first + slot.count > expected_) {
                    moldudp::PacketView view;
                    moldudp::decodePacket(slot.bytes.data(), slot.size, view);
                    deliverFrom(view, expected_ - slot.first);
                }

                // Delivered, or entirely old: free the slot.
                free_.push_back(used_[i]);
                used_[i] = used_.back();
                used_.pop_back();
                progress = true;
                break;
            }
        }
    }

    // The first sequence we can't deliver yet, i.e. the end of the hole.
    uint64_t gapEnd() const {
        uint64_t end = known_end_;
        for (uint32_t index : used_) {
            if (slots_[index].first < end) {
                end = slots_[index].first;
            }
        }
        return end;
    }

    // Decides whether we are in sync, and requests the missing range if not.
    void checkGap(uint64_t now_ns) {
        uint64_t end = gapEnd();

        if (end <= expected_) {
            state_ = GateState::InSync;
            outstanding_ = false;
            return;
        }

        if (state_ == GateState::InSync) {
            stats_.gaps++;
        }
        state_ = GateState::Recovering;

        // A request is still in flight and covers the next missing message:
        // wait for the rest of its reply (or the timer). Without this check,
        // every reply packet would trigger a new, overlapping request.
        if (outstanding_ && expected_ >= outstanding_first_ &&
            expected_ < outstanding_first_ + outstanding_count_) {
            return;
        }

        retries_ = 0;
        sendRequest(expected_, missingCount(), now_ns);
    }

    // How many messages to ask for: the whole hole, capped at max_request.
    uint16_t missingCount() const {
        uint64_t end = gapEnd();
        uint64_t missing = end > expected_ ? end - expected_ : 1;
        return static_cast<uint16_t>(missing < config_.max_request ? missing : config_.max_request);
    }

    void sendRequest(uint64_t first, uint16_t count, uint64_t now_ns) {
        outstanding_ = true;
        outstanding_first_ = first;
        outstanding_count_ = count;
        deadline_ns_ = now_ns + config_.request_timeout_ns;
        stats_.requests++;
        sink_.requestRetransmission(first, count);
    }

    // Recovery failed: skip the hole, tell the sink the books are stale.
    void giveUp(uint64_t now_ns) {
        uint64_t end = gapEnd();
        if (end > expected_) {
            stats_.stale_events++;
            stats_.messages_lost += end - expected_;
            sink_.onStale(expected_, end - expected_);
            expected_ = end;
        }

        outstanding_ = false;
        retries_ = 0;
        drain();
        checkGap(now_ns);
    }

    Sink& sink_;
    GateConfig config_;
    GateStats stats_;

    GateState state_ = GateState::InSync;
    uint64_t expected_ = 1;    // next sequence to deliver
    uint64_t known_end_ = 1;   // one past the highest sequence we know exists
    bool ended_ = false;
    uint64_t end_sequence_ = 0;

    bool outstanding_ = false;
    uint64_t outstanding_first_ = 0;
    uint16_t outstanding_count_ = 0;
    uint64_t deadline_ns_ = 0;
    int retries_ = 0;

    std::vector<Slot> slots_;
    std::vector<uint32_t> free_;
    std::vector<uint32_t> used_;
};

}  // namespace recovery
