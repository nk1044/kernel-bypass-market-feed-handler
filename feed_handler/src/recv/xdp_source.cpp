#include "recv/xdp_source.h"

#include <cerrno>
#include <cstring>
#include <ostream>
#include <stdexcept>
#include <string>
#include <system_error>

#include <arpa/inet.h>
#include <linux/if_link.h>
#include <linux/if_xdp.h>
#include <net/if.h>
#include <sys/mman.h>
#include <sys/socket.h>

#include <bpf/bpf.h>
#include <bpf/libbpf.h>
#include <xdp/libxdp.h>
#include <xdp/xsk.h>

#include "common/arch/cpu.h"
#include "common/byte_order.h"

namespace rx {

// The four rings live in plain structs from xsk.h; we hide them here so the
// header doesn't need libxdp's headers.
struct XdpSource::Rings {
    xsk_ring_prod fill;
    xsk_ring_cons completion;
    xsk_ring_cons rx;
};

// libxdp renamed this flag (and the struct field it goes in) between
// versions; the old name is still there through a union in newer versions.
#if defined(XSK_LIBXDP_FLAGS__INHIBIT_PROG_LOAD)
#define INHIBIT_PROG_LOAD XSK_LIBXDP_FLAGS__INHIBIT_PROG_LOAD
#else
#define INHIBIT_PROG_LOAD XSK_LIBBPF_FLAGS__INHIBIT_PROG_LOAD
#endif

// Older glibc headers don't define SOL_XDP.
#ifndef SOL_XDP
#define SOL_XDP 283
#endif

namespace {

constexpr std::size_t ETH_HEADER = 14;
constexpr std::size_t UDP_HEADER = 8;
constexpr uint16_t ETHERTYPE_IPV4 = 0x0800;
constexpr uint8_t PROTOCOL_UDP = 17;

[[noreturn]] void fail(const std::string& what, int error) {
    throw std::system_error(error < 0 ? -error : error, std::generic_category(), what);
}

}  // namespace

XdpSource::XdpSource(const XdpSourceConfig& config)
    : config_(config), rings_(new Rings{}) {
    ifindex_ = static_cast<int>(if_nametoindex(config.interface.c_str()));
    if (ifindex_ == 0) {
        fail("interface " + config.interface, errno);
    }

    batch_addrs_.resize(64);

    loadProgram();   // 1. XDP program on the interface
    createUmem();    // 2. shared packet memory + fill/completion rings
    createSocket();  // 3. AF_XDP socket on (interface, queue) + register in xsks_map
    fillAll();       // 4. give the kernel empty frames to write packets into
}

XdpSource::~XdpSource() {
    // Tear down in reverse order. Detaching the program matters most:
    // otherwise the feed would keep being redirected to a dead socket.
    if (xsk_) {
        xsk_socket__delete(xsk_);
    }
    if (umem_) {
        xsk_umem__delete(umem_);
    }
    if (program_) {
        xdp_program__detach(program_, ifindex_,
                            config_.native_mode ? XDP_MODE_NATIVE : XDP_MODE_SKB, 0);
        xdp_program__close(program_);
    }
    if (umem_area_) {
        munmap(umem_area_, umem_size_);
    }
    delete rings_;
}

void XdpSource::loadProgram() {
    program_ = xdp_program__open_file(config_.bpf_object.c_str(), "xdp", nullptr);
    long error = libxdp_get_error(program_);
    if (error) {
        program_ = nullptr;
        fail("open XDP program " + config_.bpf_object, static_cast<int>(error));
    }

    // Attach first: that loads the program and creates its maps in the kernel.
    // Until the feed_config_map is filled in, the program matches nothing and
    // passes every packet to the normal stack, so attaching first is safe.
    int result = xdp_program__attach(program_, ifindex_,
                                     config_.native_mode ? XDP_MODE_NATIVE : XDP_MODE_SKB, 0);
    if (result) {
        xdp_program__close(program_);
        program_ = nullptr;
        fail("attach XDP program to " + config_.interface, result);
    }

    // Tell the program which packets are the feed.
    struct {
        uint32_t group;
        uint16_t port;
        uint16_t pad;
    } feed {};
    inet_pton(AF_INET, config_.group.c_str(), &feed.group);  // network byte order
    feed.port = htons(config_.port);

    int config_fd = bpf_object__find_map_fd_by_name(xdp_program__bpf_obj(program_), "feed_config_map");
    if (config_fd < 0) {
        fail("find feed_config_map", config_fd);
    }

    uint32_t key = 0;
    if (bpf_map_update_elem(config_fd, &key, &feed, BPF_ANY) != 0) {
        fail("write feed_config_map", errno);
    }
}

void XdpSource::createUmem() {
    umem_size_ = static_cast<std::size_t>(config_.frames) * config_.frame_size;

    // Huge pages if available (fewer TLB misses), otherwise normal pages.
    umem_area_ = mmap(nullptr, umem_size_, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0);
    huge_pages_ = umem_area_ != MAP_FAILED;
    if (!huge_pages_) {
        umem_area_ = mmap(nullptr, umem_size_, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (umem_area_ == MAP_FAILED) {
            umem_area_ = nullptr;
            fail("mmap UMEM", errno);
        }
    }

    xsk_umem_config umem_config {};
    // Fill ring as big as the UMEM, so EVERY frame can be waiting for a packet.
    // (With the default 2048 only half the frames were in use, and bursts ran
    // the Fill ring empty: measured 148 drops in a 1 M message run.)
    umem_config.fill_size = config_.frames;
    umem_config.comp_size = XSK_RING_CONS__DEFAULT_NUM_DESCS;
    umem_config.frame_size = config_.frame_size;
    umem_config.frame_headroom = 0;
    umem_config.flags = 0;

    int result = xsk_umem__create(&umem_, umem_area_, umem_size_,
                                  &rings_->fill, &rings_->completion, &umem_config);
    if (result) {
        umem_ = nullptr;
        fail("xsk_umem__create", result);
    }
}

void XdpSource::createSocket() {
    xsk_socket_config socket_config {};
    socket_config.rx_size = config_.frames;
    socket_config.tx_size = XSK_RING_PROD__DEFAULT_NUM_DESCS;
    // We load our own program, so libxdp must not load its default one.
    socket_config.libbpf_flags = INHIBIT_PROG_LOAD;
    socket_config.xdp_flags = config_.native_mode ? XDP_FLAGS_DRV_MODE : XDP_FLAGS_SKB_MODE;
    socket_config.bind_flags = static_cast<uint16_t>(
        (config_.zero_copy ? XDP_ZEROCOPY : XDP_COPY) | XDP_USE_NEED_WAKEUP);

    int result = xsk_socket__create(&xsk_, config_.interface.c_str(),
                                    static_cast<uint32_t>(config_.queue), umem_,
                                    &rings_->rx, nullptr, &socket_config);
    if (result) {
        xsk_ = nullptr;
        fail("xsk_socket__create on " + config_.interface + " queue " +
             std::to_string(config_.queue), result);
    }

    // Put our socket in the program's map, at our queue number.
    int map_fd = bpf_object__find_map_fd_by_name(xdp_program__bpf_obj(program_), "xsks_map");
    if (map_fd < 0) {
        fail("find xsks_map", map_fd);
    }
    result = xsk_socket__update_xskmap(xsk_, map_fd);
    if (result) {
        fail("xsk_socket__update_xskmap", result);
    }
}

// Hands every frame we can to the kernel via the Fill ring.
void XdpSource::fillAll() {
    uint32_t count = config_.frames;

    uint32_t index = 0;
    if (xsk_ring_prod__reserve(&rings_->fill, count, &index) != count) {
        throw std::runtime_error("could not reserve the Fill ring");
    }
    for (uint32_t i = 0; i < count; ++i) {
        *xsk_ring_prod__fill_addr(&rings_->fill, index + i) =
            static_cast<uint64_t>(i) * config_.frame_size;
    }
    xsk_ring_prod__submit(&rings_->fill, count);
}

// With need_wakeup, the kernel sometimes stops polling the Fill ring until we
// "kick" it with a system call. This only happens when it has gone idle.
void XdpSource::kick() {
    if (xsk_ring_prod__needs_wakeup(&rings_->fill)) {
        wakeups_++;
        recvfrom(xsk_socket__fd(xsk_), nullptr, 0, MSG_DONTWAIT, nullptr, nullptr);
    }
}

int XdpSource::poll(Packet* packets, int max) {
    if (max > static_cast<int>(batch_addrs_.size())) {
        max = static_cast<int>(batch_addrs_.size());
    }

    uint32_t index = 0;
    uint32_t received = xsk_ring_cons__peek(&rings_->rx, static_cast<uint32_t>(max), &index);
    batch_count_ = received;

    if (received == 0) {
        kick();
        return 0;
    }

    uint64_t now = readCounter();
    int out = 0;

    for (uint32_t i = 0; i < received; ++i) {
        const xdp_desc* desc = xsk_ring_cons__rx_desc(&rings_->rx, index + i);
        const auto* frame = static_cast<const uint8_t*>(xsk_umem__get_data(umem_area_, desc->addr));
        uint32_t length = desc->len;

        // Remember the frame start, to give it back to the Fill ring.
        batch_addrs_[i] = desc->addr & ~static_cast<uint64_t>(config_.frame_size - 1);

        // Parse Ethernet -> IPv4 -> UDP ourselves (the kernel stack was skipped).
        if (length < ETH_HEADER + 20 + UDP_HEADER || read_be16(frame + 12) != ETHERTYPE_IPV4) {
            not_feed_++;
            continue;
        }

        const uint8_t* ip = frame + ETH_HEADER;
        std::size_t ip_header = static_cast<std::size_t>(ip[0] & 0x0F) * 4;
        if (ip[9] != PROTOCOL_UDP || ETH_HEADER + ip_header + UDP_HEADER > length) {
            not_feed_++;
            continue;
        }

        const uint8_t* udp = ip + ip_header;
        std::size_t udp_length = read_be16(udp + 4);
        std::size_t payload_offset = ETH_HEADER + ip_header + UDP_HEADER;
        if (udp_length < UDP_HEADER || payload_offset + (udp_length - UDP_HEADER) > length) {
            not_feed_++;
            continue;
        }

        packets[out].data = frame + payload_offset;
        packets[out].size = udp_length - UDP_HEADER;
        packets[out].rx_ticks = now;
        packets[out].kernel_ns = 0;
        out++;
    }

    // Every frame was a non-feed packet: release them straight away.
    if (out == 0) {
        release();
    }
    return out;
}

void XdpSource::release() {
    if (batch_count_ == 0) {
        return;
    }

    xsk_ring_cons__release(&rings_->rx, batch_count_);

    // Same frames go back on the Fill ring for the kernel to reuse.
    uint32_t index = 0;
    while (xsk_ring_prod__reserve(&rings_->fill, batch_count_, &index) != batch_count_) {
        kick();
        cpuRelax();
    }
    for (uint32_t i = 0; i < batch_count_; ++i) {
        *xsk_ring_prod__fill_addr(&rings_->fill, index + i) = batch_addrs_[i];
    }
    xsk_ring_prod__submit(&rings_->fill, batch_count_);

    batch_count_ = 0;
}

void XdpSource::printStats(std::ostream& out) const {
    xdp_statistics stats {};
    socklen_t length = sizeof(stats);
    int fd = xsk_socket__fd(xsk_);

    out << "xdp mode:         " << (config_.native_mode ? "native" : "generic (skb)")
        << (config_.zero_copy ? ", zero-copy" : ", copy")
        << ", UMEM on " << (huge_pages_ ? "huge pages" : "normal pages") << '\n';

    if (getsockopt(fd, SOL_XDP, XDP_STATISTICS, &stats, &length) == 0) {
        out << "xdp rx_dropped:   " << stats.rx_dropped << '\n'
            << "xdp ring full:    " << stats.rx_ring_full << '\n'
            << "xdp fill empty:   " << stats.rx_fill_ring_empty_descs << '\n'
            << "xdp invalid desc: " << stats.rx_invalid_descs << '\n';
    }
    out << "not feed frames:  " << not_feed_ << '\n'
        << "fill wakeups:     " << wakeups_ << '\n';
}

}  // namespace rx
