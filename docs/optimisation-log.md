# Optimisation Log

Each entry: what changed, why, before, after, and whether it was kept.
Numbers are from `itch_replay` on the first 100 M messages of 12302019.NASDAQ_ITCH50
unless stated otherwise. Dev-machine numbers are only for before/after comparison.

| # | Change | Reason | Before | After | Kept? |
|---|--------|--------|--------|-------|-------|
| 1 | Order map capacity from 2× to 1× the pool size (8 M → 4 M entries) | Smaller table, fewer cache/TLB misses | 5.77 M msg/s, p99 458 ns | 5.20 M msg/s, p99 541 ns | No: higher load factor means longer probe chains, which cost more than the memory saved |
| 2 | Sequence gate waits while an earlier retransmission request is still in flight (was: new request after every reply packet) | Requests overlapped under heavy loss | 5 M-message lossy loopback run: 17,497 requests, 5.28 M messages resent | Same run: 9,329 requests, 1.64 M resent; paced 1% loss: 0 stale, book identical | Yes (correctness fix) |
| 3 | AF_XDP Fill and RX rings sized to the whole UMEM (4096) instead of the 2048 default; all frames pre-filled | `xdp fill empty` drops during bursts | Linux VM, generic XDP on veth, 1 M messages: 148 kernel drops, 1 gap recovered by retransmission, rx->book p99 454 µs | 0 drops, 0 gaps, rx->book p99 7.4 µs | Yes |
