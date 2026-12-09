#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>

namespace rx {

// One received UDP payload (the MoldUDP64 packet), as every receive path
// hands it to the pipeline.
struct Packet {
    const uint8_t* data = nullptr;  // points into the source's own buffer
    std::size_t size = 0;
    uint64_t rx_ticks = 0;          // readCounter() when user space got it (T2)
    uint64_t kernel_ns = 0;         // kernel receive time, CLOCK_REALTIME (T1); 0 if unknown
};

// Every receive path (blocking socket, recvmmsg, busy poll, AF_XDP) has the
// same two operations, so the pipeline is written ONCE as a template:
//
//   int n = source.poll(packets, max);   // 0 = nothing right now, -1 = error
//   ... use packets[0..n) ...
//   source.release();                     // buffers may be reused after this
//
// A C++20 concept checks this at compile time, with a readable error message
// if a source is missing a method.
template <typename T>
concept PacketSource = requires(T source, Packet* packets, int max) {
    { source.poll(packets, max) } -> std::same_as<int>;
    { source.release() } -> std::same_as<void>;
};

}  // namespace rx
