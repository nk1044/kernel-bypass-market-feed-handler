#pragma once

// The feed handler pipeline, written ONCE for every receive path:
//
//   PacketSource -> MoldUDP64 decode -> SequenceGate -> ITCH parser -> FastBook
//
// Two threading models:
//   Model A (runSingleThread): everything on one core. Lowest latency.
//   Model B (runTwoThreads):   [receive, decode, gate] --SPSC ring--> [parse, book]
//                              The receive core never waits for the book.

#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <thread>

#include "common/arch/cpu.h"
#include "common/clock.h"
#include "common/cpu_utils.h"
#include "common/latency_recorder.h"
#include "common/spsc_ring.h"
#include "moldudp/moldudp64.h"
#include "moldudp/packet_builder.h"
#include "pipeline/book_stage.h"
#include "pipeline/feed_config.h"
#include "pipeline/retrans_client.h"
#include "recovery/sequence_gate.h"
#include "recv/packet_source.h"

struct ReceiveStats {
    uint64_t packets = 0;
    uint64_t bad_packets = 0;
    uint64_t wrong_session = 0;
    uint64_t retrans_packets = 0;
    bool error = false;
    bool idle_timeout = false;
};

// ---------------------------------------------------------------------------
// Sinks: what the sequence gate calls with in-order messages
// ---------------------------------------------------------------------------

// Model A: apply each message to the book right away.
struct DirectSink {
    BookStage& stage;
    RetransClient& client;
    uint64_t current_rx_ticks = 0;

    void deliver(uint64_t sequence, const uint8_t* message, uint16_t length) {
        stage.apply(sequence, message, length, current_rx_ticks);
    }
    void requestRetransmission(uint64_t first, uint16_t count) { client.request(first, count); }
    void onStale(uint64_t, uint64_t) { stage.markStale(); }
};

// One message on its way from the receive thread to the book thread.
// ITCH messages are at most 50 bytes, so a copy fits in a fixed array.
struct RingItem {
    uint64_t rx_ticks;
    uint64_t sequence;
    uint16_t length;      // STOP_ITEM = no more messages
    uint8_t data[50];
};
constexpr uint16_t STOP_ITEM = 0xFFFF;

// Model B: copy each message into the ring for the book thread.
struct RingSink {
    SpscRing<RingItem>& ring;
    RetransClient& client;
    std::atomic<bool>& stale;
    uint64_t current_rx_ticks = 0;

    void deliver(uint64_t sequence, const uint8_t* message, uint16_t length) {
        RingItem item;
        item.rx_ticks = current_rx_ticks;
        item.sequence = sequence;
        item.length = length <= sizeof(item.data) ? length : static_cast<uint16_t>(sizeof(item.data));
        std::memcpy(item.data, message, item.length);
        ring.push(item);  // spins if the book thread is behind
    }
    void requestRetransmission(uint64_t first, uint16_t count) { client.request(first, count); }
    void onStale(uint64_t, uint64_t) { stale = true; }
};

// ---------------------------------------------------------------------------
// The receive loop (same for both models)
// ---------------------------------------------------------------------------

template <rx::PacketSource Source, typename Sink>
ReceiveStats receiveLoop(Source& source, recovery::SequenceGate<Sink>& gate, Sink& sink,
                         RetransClient& client, const FeedConfig& config,
                         LatencyRecorder& kernel_latency, const std::atomic<bool>& stop) {
    ReceiveStats stats;
    rx::Packet packets[64];
    const int max = config.batch < 64 ? config.batch : 64;

    moldudp::Session session {};
    bool have_session = false;
    if (!config.session.empty()) {
        session = moldudp::makeSession(config.session);
        client.setSession(session);
        have_session = true;
    }

    const uint64_t idle_ticks = static_cast<uint64_t>(config.idle_exit_s * counterTicksPerSecond());
    uint64_t last_packet_ticks = readCounter();

    while (!stop.load(std::memory_order_relaxed)) {
        int n = source.poll(packets, max);

        if (n < 0) {
            stats.error = true;
            break;
        }

        if (n == 0) {
            uint64_t now = readCounter();
            if (now - last_packet_ticks > idle_ticks) {
                stats.idle_timeout = true;
                break;
            }
        }

        for (int i = 0; i < n; ++i) {
            const rx::Packet& p = packets[i];
            stats.packets++;

            moldudp::PacketView view;
            if (moldudp::decodePacket(p.data, p.size, view) != moldudp::DecodeStatus::Ok) {
                stats.bad_packets++;
                continue;
            }

            if (!have_session) {
                std::memcpy(session.data(), view.session.data(), moldudp::SESSION_SIZE);
                client.setSession(session);
                have_session = true;
            } else if (std::memcmp(session.data(), view.session.data(), moldudp::SESSION_SIZE) != 0) {
                stats.wrong_session++;
                continue;
            }

            // T1 -> T2: kernel receive -> user space (socket paths only),
            // skipped during the warm-up like the other measurements
            if (p.kernel_ns != 0 && view.sequence > config.warmup) {
                kernel_latency.record(realtimeNs() - p.kernel_ns);
            }

            sink.current_rx_ticks = p.rx_ticks;
            gate.onPacket(p.data, p.size, view, ticksToNs(p.rx_ticks));
        }

        if (n > 0) {
            last_packet_ticks = packets[n - 1].rx_ticks;
            source.release();
        }

        // Retransmission replies only come after a request, so this extra
        // system call happens only while recovering (not on the fast path).
        if (gate.state() == recovery::GateState::Recovering) {
            std::size_t size = 0;
            while ((size = client.poll()) > 0) {
                moldudp::PacketView view;
                if (moldudp::decodePacket(client.buffer(), size, view) == moldudp::DecodeStatus::Ok) {
                    stats.retrans_packets++;
                    sink.current_rx_ticks = readCounter();
                    gate.onPacket(client.buffer(), size, view, ticksToNs(sink.current_rx_ticks));
                }
            }
            gate.onTimer(ticksToNs(readCounter()));
        }

        if (gate.finished()) {
            break;
        }
    }

    return stats;
}

// ---------------------------------------------------------------------------
// Model A: one thread does everything
// ---------------------------------------------------------------------------

template <rx::PacketSource Source>
ReceiveStats runSingleThread(Source& source, BookStage& stage, RetransClient& client,
                             const FeedConfig& config, LatencyRecorder& kernel_latency,
                             recovery::GateStats& gate_stats, const std::atomic<bool>& stop) {
    pinThreadToCore(config.core);

    DirectSink sink{stage, client};
    recovery::SequenceGate<DirectSink> gate(sink, config.gate);

    ReceiveStats stats = receiveLoop(source, gate, sink, client, config, kernel_latency, stop);
    gate_stats = gate.stats();
    return stats;
}

// ---------------------------------------------------------------------------
// Model B: receive thread + book thread, joined by an SPSC ring
// ---------------------------------------------------------------------------

template <rx::PacketSource Source>
ReceiveStats runTwoThreads(Source& source, BookStage& stage, RetransClient& client,
                           const FeedConfig& config, LatencyRecorder& kernel_latency,
                           recovery::GateStats& gate_stats, const std::atomic<bool>& stop,
                           uint64_t& ring_full_spins) {
    SpscRing<RingItem> ring(config.ring_size);
    std::atomic<bool> stale{false};

    // Book thread: pop -> parse -> book, until the STOP item arrives.
    std::thread book_thread([&] {
        pinThreadToCore(config.book_core);
        RingItem item;

        while (true) {
            if (!ring.tryPop(item)) {
                cpuRelax();
                continue;
            }
            if (item.length == STOP_ITEM) {
                break;
            }
            stage.apply(item.sequence, item.data, item.length, item.rx_ticks);
        }
    });

    pinThreadToCore(config.core);

    RingSink sink{ring, client, stale};
    recovery::SequenceGate<RingSink> gate(sink, config.gate);

    ReceiveStats stats = receiveLoop(source, gate, sink, client, config, kernel_latency, stop);

    RingItem stop_item {};
    stop_item.length = STOP_ITEM;
    ring.push(stop_item);
    book_thread.join();

    if (stale) {
        stage.markStale();
    }
    gate_stats = gate.stats();
    ring_full_spins = ring.fullSpins();
    return stats;
}
