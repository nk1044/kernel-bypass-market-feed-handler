# Optimisation Log

Each entry: what changed, why, before, after, and whether it was kept.
Numbers are from `itch_replay` on the first 100 M messages of 12302019.NASDAQ_ITCH50
unless stated otherwise. Dev-machine numbers are only for before/after comparison.

| # | Change | Reason | Before | After | Kept? |
|---|--------|--------|--------|-------|-------|
| 1 | Order map capacity from 2× to 1× the pool size (8 M → 4 M entries) | Smaller table, fewer cache/TLB misses | 5.77 M msg/s, p99 458 ns | 5.20 M msg/s, p99 541 ns | No: higher load factor means longer probe chains, which cost more than the memory saved |
