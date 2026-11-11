# TODO: Background Before Building the Feed Handler

A feed handler sits where three fields meet: **market structure**, **binary protocols and networking**, and **low-latency C++**. Work through the reading first, then the warm-up projects.

---

## Part 1: Reading (in this order)

### A. The domain: what is a market, and what is the data describing?

- [ ] **"Trading and Exchanges" by Larry Harris** ([publisher page](https://www.acsu.buffalo.edu/~keechung/MGF743/Readings/Trading-Exchanges-Market-Microstructure-Practitioners%20Draft%20Copy.pdf)), chapters 1–8 and 13–14 only (order types, limit order books, bid/ask, spread, market makers, liquidity)
- [ ] **"Algorithmic Trading and DMA" by Barry Johnson** ([Goodreads](https://www.goodreads.com/book/show/7346602)), chapters on market microstructure, order types and market data (L1/L2/L3, how feeds work)
- [ ] **Databento microstructure guide** (free): [index of all terms](https://databento.com/microstructure)
  - [ ] [What are market data schemas?](https://databento.com/blog/market-data-schemas) (blog post: L1/L2/L3, MBO vs MBP)
  - [ ] [MBO (market by order)](https://databento.com/microstructure/mbo) · [MBP (market by price)](https://databento.com/microstructure/mbp)
  - [ ] [Level 1](https://databento.com/microstructure/level-1-market-data) · [Level 2](https://databento.com/microstructure/level-2-market-data) · [Level 3](https://databento.com/microstructure/level-3-market-data)
- [ ] *(Optional, for motivation)* [Flash Boys by Michael Lewis](https://en.wikipedia.org/wiki/Flash_Boys), or [Trading at the Speed of Light by Donald MacKenzie](https://www.goodreads.com/search?q=Trading+at+the+Speed+of+Light+MacKenzie)

### B. Project specs

- [ ] **MoldUDP64 spec**: [official PDF](https://m.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf) · [local copy](simulator/docs/02.moldudp64.pdf). Re-read it after section A, focusing on why sequence numbers and gaps matter.
- [ ] **NASDAQ TotalView-ITCH 5.0 spec**: [official PDF](https://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf) · [local notes](<simulator/docs/01.NASDAQ ITCH 5.0 File Reference.md>). For every message type, ask "what event in the order book does this represent?"
- [ ] **ITCH sample data files**: [emi.nasdaq.com/ITCH/Nasdaq ITCH/](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/) (multi-GB `.gz` files; see [scripts/fetch_itch.sh](scripts/fetch_itch.sh))

### C. Low-latency C++ and systems

- [ ] **Carl Cook, "When a Microsecond Is an Eternity" (CppCon 2017)**: [YouTube](https://www.youtube.com/watch?v=NH1Tta7purM) · [slides](https://github.com/CppCon/CppCon2017). Watch this first.
- [ ] **David Gross, "When Nanoseconds Matter: Ultrafast Trading Systems in C++" (CppCon 2024)**: [YouTube](https://www.youtube.com/watch?v=sX2nF1fW7kI) · [slides](https://github.com/CppCon/CppCon2024). Covers order book data structures, lock-free queues and measurement.
- [ ] **Beej's Guide to Network Programming** (free): [beej.us/guide/bgnet](https://beej.us/guide/bgnet/). UDP sockets, multicast basics.
- [ ] **"What Every Programmer Should Know About Memory" by Ulrich Drepper**: [PDF](https://www.akkadia.org/drepper/cpumemory.pdf). Sections 3 and 6 (caches); skim it.
- [ ] *(Reference only)* **"Building Low Latency Applications with C++" by Sourav Ghosh**: [book's code on GitHub](https://github.com/PacktPublishing/Building-Low-Latency-Applications-with-CPP). Use it to check your design *after* you've tried it yourself.

### Terms to explain in two sentences each

- [ ] [Bid](https://databento.com/microstructure/bid), [ask](https://databento.com/microstructure/ask), [spread](https://databento.com/microstructure/bid-ask-spread), top of book ([L1](https://databento.com/microstructure/level-1-market-data)), depth ([L2](https://databento.com/microstructure/level-2-market-data))
- [ ] [Order book](https://en.wikipedia.org/wiki/Order_book), [order types](https://en.wikipedia.org/wiki/Order_(exchange)) (limit, market, cancel, replace), execution, partial fill
- [ ] L1 / L2 / L3, [MBO](https://databento.com/microstructure/mbo) / [MBP](https://databento.com/microstructure/mbp), [tick size](https://databento.com/microstructure/tick-size)
- [ ] [Unicast](https://en.wikipedia.org/wiki/Unicast) vs [multicast](https://en.wikipedia.org/wiki/IP_multicast)
- [ ] Sequence number, gap detection, retransmission/recovery, snapshot (all covered in the [MoldUDP64 spec](https://m.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf))
- [ ] [Endianness](https://en.wikipedia.org/wiki/Endianness)
- [ ] [Latency](https://en.wikipedia.org/wiki/Latency_(engineering)) vs [throughput](https://en.wikipedia.org/wiki/Network_throughput), [percentiles](https://en.wikipedia.org/wiki/Percentile) (p99)
- [ ] [Kernel bypass](https://databento.com/microstructure/kernel-bypass)

If you can't explain one, go back to the reading.

---

## Part 2: Warm-up C++ projects (each a day or two)

- [ ] **1. Binary struct parser**: write fixed-layout records to a file in big-endian, then read them back and print them. Use `memcpy` and manual byte swaps, not `reinterpret_cast`.
  - *Teaches:* endianness, packed layouts, `std::span`, bounds checking
  - *Maps to:* ITCH/MoldUDP decoding
  - *Refs:* [std::span](https://en.cppreference.com/w/cpp/container/span) · [std::byteswap](https://en.cppreference.com/w/cpp/numeric/byteswap) · [Endianness](https://en.wikipedia.org/wiki/Endianness)

- [ ] **2. Text-driven limit order book**: read commands like `ADD id side price qty`, `CANCEL id`, `EXEC id qty`, and print best bid/ask and depth after each one.
  - *Teaches:* price levels, order lookup by ID, why `std::map` is slow
  - *Maps to:* the book your ITCH messages build
  - *Refs:* [Order book](https://en.wikipedia.org/wiki/Order_book) · [David Gross talk](https://www.youtube.com/watch?v=sX2nF1fW7kI) (order book section)

- [ ] **3. UDP sender and receiver**: the sender stamps each packet with a sequence number; the receiver detects gaps and reorders. Make the sender randomly drop packets on purpose. Then try multicast.
  - *Teaches:* sockets, sequence tracking, gap handling
  - *Maps to:* MoldUDP64 session layer
  - *Refs:* [Beej's Guide](https://beej.us/guide/bgnet/) · [IP multicast](https://en.wikipedia.org/wiki/IP_multicast) · [MoldUDP64 spec](https://m.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf)

- [ ] **4. SPSC ring buffer**: a single-producer, single-consumer queue built on `std::atomic`. Benchmark it against `std::mutex` + `std::queue`.
  - *Teaches:* memory ordering, false sharing, cache lines
  - *Maps to:* handing messages between threads
  - *Refs:* [std::memory_order](https://en.cppreference.com/w/cpp/atomic/memory_order) · [False sharing](https://en.wikipedia.org/wiki/False_sharing) · [Erik Rigtorp: Optimizing a ring buffer](https://rigtorp.se/ringbuffer/) (read *after* your first attempt) · [rigtorp/SPSCQueue](https://github.com/rigtorp/SPSCQueue)

- [ ] **5. Latency histogram**: time an operation a million times and report p50, p99, p99.9 and max.
  - *Teaches:* measuring correctly; why averages lie
  - *Maps to:* benchmarking the handler
  - *Refs:* [Gil Tene, "How NOT to Measure Latency"](https://www.youtube.com/watch?v=lJ8ydIuPFeU) · [Chandler Carruth, "Tuning C++: Benchmarks, and CPUs, and Compilers!"](https://www.youtube.com/watch?v=nXaxk27zwlk) · [Google Benchmark](https://github.com/google/benchmark)

- [ ] **6. ITCH message counter**: read a NASDAQ sample ITCH file and count messages by type. Nothing else.
  - *Teaches:* reading the real format end to end
  - *Maps to:* step zero of the real project
  - *Refs:* [ITCH 5.0 spec](https://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf) · [sample files](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/)

After #2 and #6, the real project becomes "glue #6 to #2," with #3 underneath and #4/#5 for performance.

---

## Suggested start

1. [Harris](https://global.oup.com/academic/product/trading-and-exchanges-9780195144703) (selected chapters) + [Databento guide](https://databento.com/microstructure)
2. [Carl Cook talk](https://www.youtube.com/watch?v=NH1Tta7purM)
3. Projects 1 and 2
4. Re-read the [ITCH spec](https://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf)

---

## When stuck on a spec, ask:

1. **What real-world event does this message represent?** (Domain)
2. **What state do I need to keep to handle it?** (Data structure)
3. **What can go wrong?** Truncated bytes, unknown order ID, a gap in sequence. (Error handling)
4. **Draw it on paper before you code it.**
