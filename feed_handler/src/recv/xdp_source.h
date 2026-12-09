#pragma once

// AF_XDP receive path (Linux only, needs libxdp + libbpf).
// Only compiled when CMake finds them (it then defines HAVE_XDP).

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "recv/packet_source.h"

struct xsk_umem;
struct xsk_socket;
struct xdp_program;

namespace rx {

struct XdpSourceConfig {
    std::string interface = "veth1";
    int queue = 0;               // RX queue to bind to
    bool native_mode = false;    // false = generic (SKB) mode, true = driver mode
    bool zero_copy = false;      // XDP_ZEROCOPY (needs driver support)
    std::string group = "239.1.1.1";
    uint16_t port = 30001;
    std::string bpf_object;      // path to feed_filter.bpf.o
    uint32_t frames = 4096;      // UMEM frames (power of two; also the Fill/RX ring size)
    uint32_t frame_size = 4096;  // bytes per frame
};

// Receives the feed through an AF_XDP socket.
//
// Packets skip most of the kernel network stack: the XDP program redirects
// feed frames into UMEM (memory we allocated and shared with the kernel), and
// we read them from the RX ring. We parse the Ethernet, IPv4 and UDP headers
// ourselves and hand the UDP payload (the MoldUDP64 packet) to the pipeline.
//
// The cycle, per batch:
//   poll():    peek RX ring -> frames with packets in them
//   release(): give the RX descriptors back, put the same frames on the FILL
//              ring so the kernel can reuse them
//
// The pipeline must be finished with a batch before release(): the sequence
// gate COPIES any packet it buffers, so frames are never held for long (a
// starved Fill ring would drop packets).
class XdpSource {
public:
    explicit XdpSource(const XdpSourceConfig& config);
    ~XdpSource();

    XdpSource(const XdpSource&) = delete;
    XdpSource& operator=(const XdpSource&) = delete;

    int poll(Packet* packets, int max);
    void release();

    void printStats(std::ostream& out) const;

    uint64_t notFeed() const { return not_feed_; }
    uint64_t wakeups() const { return wakeups_; }

private:
    void loadProgram();
    void createUmem();
    void createSocket();
    void fillAll();
    void kick();

    XdpSourceConfig config_;
    int ifindex_ = 0;

    void* umem_area_ = nullptr;
    std::size_t umem_size_ = 0;
    bool huge_pages_ = false;

    // libxdp objects (opaque pointers; the ring structs live in the .cpp)
    xsk_umem* umem_ = nullptr;
    xsk_socket* xsk_ = nullptr;
    xdp_program* program_ = nullptr;
    struct Rings;
    Rings* rings_ = nullptr;

    std::vector<uint64_t> batch_addrs_;  // frames handed out by the last poll()
    uint32_t batch_count_ = 0;

    uint64_t not_feed_ = 0;
    uint64_t wakeups_ = 0;
};

static_assert(PacketSource<XdpSource>);

}  // namespace rx
