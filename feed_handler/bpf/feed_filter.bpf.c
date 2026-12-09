// XDP program: sends the market data feed to our AF_XDP socket, and lets
// every other packet continue through the normal kernel network stack.
//
// Runs inside the kernel on EVERY received frame, before (native mode) or
// just after (generic mode) the kernel creates its packet object.
//
// Build: clang -O2 -g -target bpf -c feed_filter.bpf.c -o feed_filter.bpf.o
// (CMake does this automatically when libbpf and libxdp are installed.)
//
// The kernel verifier rejects any packet read that is not first checked
// against data_end, so every header is bounds-checked before it is used.

#include <linux/bpf.h>
#include <linux/if_ether.h>
#include <linux/in.h>
#include <linux/ip.h>
#include <linux/udp.h>

#include <bpf/bpf_endian.h>
#include <bpf/bpf_helpers.h>

// Which packets are "the feed". Filled in by user space before attaching.
// Both values are in network byte order.
struct feed_config {
    __u32 group;  // multicast group address, e.g. 239.1.1.1
    __u16 port;   // UDP destination port, e.g. 30001
    __u16 pad;
};

struct {
    __uint(type, BPF_MAP_TYPE_ARRAY);
    __uint(max_entries, 1);
    __type(key, __u32);
    __type(value, struct feed_config);
} feed_config_map SEC(".maps");

// RX queue number -> AF_XDP socket. User space puts its socket here.
struct {
    __uint(type, BPF_MAP_TYPE_XSKMAP);
    __uint(max_entries, 64);
    __type(key, __u32);
    __type(value, __u32);
} xsks_map SEC(".maps");

// Debug counters: [0] = redirected feed packets, [1] = passed to the stack.
struct {
    __uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
    __uint(max_entries, 2);
    __type(key, __u32);
    __type(value, __u64);
} counters SEC(".maps");

static __always_inline void count(__u32 index) {
    __u64* value = bpf_map_lookup_elem(&counters, &index);
    if (value) {
        *value += 1;
    }
}

SEC("xdp")
int feed_filter(struct xdp_md* ctx) {
    void* data = (void*)(long)ctx->data;
    void* data_end = (void*)(long)ctx->data_end;

    // 1. Ethernet: only IPv4
    struct ethhdr* eth = data;
    if ((void*)(eth + 1) > data_end) {
        return XDP_PASS;
    }
    if (eth->h_proto != bpf_htons(ETH_P_IP)) {
        return XDP_PASS;
    }

    // 2. IPv4: only UDP
    struct iphdr* ip = (void*)(eth + 1);
    if ((void*)(ip + 1) > data_end) {
        return XDP_PASS;
    }
    if (ip->protocol != IPPROTO_UDP || ip->ihl < 5) {
        return XDP_PASS;
    }

    // 3. UDP (the IP header can be longer than 20 bytes: use ihl)
    struct udphdr* udp = (void*)ip + ip->ihl * 4;
    if ((void*)(udp + 1) > data_end) {
        return XDP_PASS;
    }

    // 4. Is it our feed (group address and port)?
    __u32 key = 0;
    struct feed_config* config = bpf_map_lookup_elem(&feed_config_map, &key);
    if (!config) {
        return XDP_PASS;
    }
    if (ip->daddr != config->group || udp->dest != config->port) {
        count(1);
        return XDP_PASS;
    }

    // 5. Redirect to the AF_XDP socket bound to this RX queue.
    //    If there is none, fall back to the normal stack (XDP_PASS).
    count(0);
    return bpf_redirect_map(&xsks_map, ctx->rx_queue_index, XDP_PASS);
}

char _license[] SEC("license") = "GPL";
