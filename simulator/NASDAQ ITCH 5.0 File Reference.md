# NASDAQ ITCH 5.0 File Reference

## What an ITCH file is

An ITCH file is a full trading day of NASDAQ order book events, stored as binary messages one after another. NASDAQ TotalView-ITCH 5.0 is the protocol NASDAQ uses to broadcast every change to its order books: every order added, executed, cancelled, replaced or deleted, for every stock, with nanosecond timestamps.

- **Live:** the same messages are sent over UDP multicast inside MoldUDP64 packets.
- **File:** NASDAQ publishes sample days (e.g. `01302019.NASDAQ_ITCH50.gz`) at `https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/`.
- **Size:** a few GB gzipped, roughly 8–12 GB uncompressed, roughly 300–400 million messages per day.
- **Why it matters:** it records every individual order ("market-by-order" / Level 3 data), so you can rebuild the complete limit order book for any stock at any moment.

The file is binary: it cannot be read in a text editor or Excel. Peek at it with `xxd file | head` (or `zcat file.gz | xxd | head`). The authoritative source for every layout below is the NASDAQ TotalView-ITCH 5.0 specification PDF on nasdaqtrader.com.

## File structure

The file is a plain sequence of `[2-byte length][message]` blocks, with no file header, no separators and no padding.

```
[len][message][len][message][len][message] ... until end of file

example:
[00 24][A ... 36 bytes][00 13][D ... 19 bytes][00 1F][E ... 31 bytes] ...
```

- **Length prefix:** 2 bytes, big-endian, unsigned. It gives the size of the message that follows, *not* counting the 2 length bytes.
- **Message:** starts with a 1-byte type letter (`A`, `D`, `E`...). The type decides the meaning of every byte after it.

**Two separate jobs:**

| Part | Job | Question it answers |
| --- | --- | --- |
| Length prefix | Framing | Where does this message end and the next begin? |
| Type byte | Meaning | How do I read the bytes inside this message? |

**Why the prefix exists even though each type has a fixed size:**

1. Skip types you don't care about by jumping `len` bytes, without knowing their layout.
2. Survive new message types: an old parser skips them instead of losing its place.
3. Detect corruption or parser bugs: `len` must equal the spec size for that type.
4. Same framing as MoldUDP64 packets, so file and network code walk messages identically.

**Walking the file:**

1. `pos = 0`
2. Read 2 bytes at `pos` → `len`.
3. The message is bytes `[pos + 2, pos + 2 + len)`. Its first byte is the type.
4. Handle or skip it.
5. `pos += 2 + len`; repeat until `pos` reaches the end of the file.

## Data types and encoding

Every field is one of five fixed-size kinds; there is no text parsing and no floating point anywhere.

| Kind | Size (bytes) | Encoding | Example bytes | Decoded |
| --- | --- | --- | --- | --- |
| Integer | 1, 2, 4, 6 or 8 | Unsigned, **big-endian** (most significant byte first) | `00 00 00 64` | 100 |
| Alpha | 1 to 8 | ASCII, left-justified, padded with spaces, no `\0` | `41 41 50 4C 20 20 20 20` | `"AAPL    "` |
| Price(4) | 4 | Integer with **4** implied decimal places | `00 1B D6 F4` = 1824500 | $182.4500 |
| Price(8) | 8 | Integer with **8** implied decimal places (MWCB levels only) | 1824500000000 | $18245.00000000 |
| Timestamp | 6 | Nanoseconds since midnight (US Eastern) | `1F 1A CE D9 F0 00` = 34200000000000 | 09:30:00.000000000 |

Notes:

- **Endianness:** x86\_64 and arm64 are little-endian, so every multi-byte integer must be byte-swapped when read. Read with `memcpy` into a local integer, then a byte-swap builtin (e.g. `__builtin_bswap32`). Never cast the buffer pointer to an integer pointer: fields are unaligned.
- **6-byte timestamp:** there is no 6-byte integer type. Read it as two big-endian parts (2 + 4 bytes) and combine: `(hi << 32) | lo`.
- **Prices stay integers** in the parser and the book. Divide by 10,000 only when printing.
- **Order reference numbers** (8 bytes) are unique for the whole day across all stocks.
- **Stock Locate** (2 bytes) is a small per-day integer ID for a stock, assigned by the `R` messages. Use it as a direct array index.

## Common header (first 11 bytes of every message)

Every message type starts with the same 11-byte header; the type-specific fields always begin at offset 11.

| Offset | Size | Field | Meaning |
| --- | --- | --- | --- |
| 0 | 1 | Message Type | ASCII letter (`A`, `D`, `R`...) that decides the rest of the layout |
| 1 | 2 | Stock Locate | Per-day stock ID (0 for messages not tied to a stock, e.g. `S`) |
| 3 | 2 | Tracking Number | NASDAQ internal tracking number; usually ignored |
| 5 | 6 | Timestamp | Nanoseconds since midnight |

```
offset:  0      1         3          5           11
         [type ][locate  ][tracking ][timestamp ][ ...type-specific fields... ]
size:    1      2         2          6
```

In the per-type tables below, the header is written as one row (offsets 0–10) and the remaining fields start at offset 11.

## All message types at a glance

ITCH 5.0 has 23 message types, each with one fixed length; only the 7 order messages change the visible order book.

| Type | Name | Length (bytes) | Category | Changes the book? |
| --- | --- | --- | --- | --- |
| `S` | System Event | 12 | System | No (marks session phases) |
| `R` | Stock Directory | 39 | Reference | No (maps locate → symbol) |
| `H` | Stock Trading Action | 25 | Status | No |
| `Y` | Reg SHO Restriction | 20 | Status | No |
| `L` | Market Participant Position | 26 | Status | No |
| `V` | MWCB Decline Level | 35 | Status | No |
| `W` | MWCB Status | 12 | Status | No |
| `K` | IPO Quoting Period Update | 28 | Status | No |
| `J` | LULD Auction Collar | 35 | Status | No |
| `h` | Operational Halt | 21 | Status | No |
| `A` | Add Order | 36 | Order | **Yes** |
| `F` | Add Order with MPID | 40 | Order | **Yes** |
| `E` | Order Executed | 31 | Order | **Yes** |
| `C` | Order Executed with Price | 36 | Order | **Yes** |
| `X` | Order Cancel | 23 | Order | **Yes** |
| `D` | Order Delete | 19 | Order | **Yes** |
| `U` | Order Replace | 35 | Order | **Yes** |
| `P` | Trade (non-cross) | 44 | Trade | No (hidden orders) |
| `Q` | Cross Trade | 40 | Trade | No |
| `B` | Broken Trade | 19 | Trade | No |
| `I` | NOII (auction imbalance) | 50 | Auction | No |
| `N` | Retail Price Improvement Indicator | 20 | Other | No |
| `O` | Direct Listing Price Discovery | 48 | Other | No |

Note that `h` (lowercase) and `H` (uppercase) are different types. A parser that only builds the book needs to decode `A F E C X D U`, plus `R` and `S` for context; everything else is skipped by its length.

## System and reference messages

These describe the trading day and the stocks; the book uses only `S` and `R`, the rest are status information you can skip.

### `S` System Event — 12 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header | Stock Locate = 0 |
| 11 | 1 | Event Code | `O` start of messages · `S` start of system hours · `Q` start of market hours (09:30) · `M` end of market hours (16:00) · `E` end of system hours · `C` end of messages |

### `R` Stock Directory — 39 bytes

One per stock at the start of the day. It links the Stock Locate number to the symbol.

| Offset | Size | Field | Notes |
| --- | --- | --- | --- |
| 0–10 | 11 | Header | Stock Locate = the ID being defined |
| 11 | 8 | Stock | Symbol, e.g. ` AAPL     ` |
| 19 | 1 | Market Category | `Q` Global Select, `G` Global Market, `S` Capital Market, `N` NYSE, `A` NYSE American, `P` NYSE Arca, `Z` BATS, `V` IEX, space = N/A |
| 20 | 1 | Financial Status Indicator | `N` normal, `D` deficient, `E` delinquent, etc. |
| 21 | 4 | Round Lot Size | Usually 100 |
| 25 | 1 | Round Lots Only | `Y` / `N` |
| 26 | 1 | Issue Classification | e.g. `C` common stock, `E` ETF |
| 27 | 2 | Issue Sub-Type | Alpha code |
| 29 | 1 | Authenticity | `P` live, `T` test |
| 30 | 1 | Short Sale Threshold Indicator | `Y` / `N` / space |
| 31 | 1 | IPO Flag | `Y` / `N` / space |
| 32 | 1 | LULD Reference Price Tier | `1` / `2` / space |
| 33 | 1 | ETP Flag | `Y` / `N` / space |
| 34 | 4 | ETP Leverage Factor | Integer |
| 38 | 1 | Inverse Indicator | `Y` / `N` |

### `H` Stock Trading Action — 25 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Symbol |
| 19 | 1 | Trading State | `H` halted, `P` paused, `Q` quotation only, `T` trading |
| 20 | 1 | Reserved |  |
| 21 | 4 | Reason | Alpha reason code |

### `Y` Reg SHO Short Sale Price Test Restriction — 20 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Symbol |
| 19 | 1 | Reg SHO Action | `0` no restriction, `1` restriction in effect (price drop), `2` restriction remains in effect |

### `L` Market Participant Position — 26 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 4 | MPID | Market participant ID |
| 15 | 8 | Stock | Symbol |
| 23 | 1 | Primary Market Maker | `Y` / `N` |
| 24 | 1 | Market Maker Mode | `N` normal, `P` passive, `S` syndicate, `R` pre-syndicate, `L` penalty |
| 25 | 1 | Market Participant State | `A` active, `E` excused, `W` withdrawn, `S` suspended, `D` deleted |

### `V` MWCB Decline Level — 35 bytes

Market-wide circuit breaker levels for the day.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Level 1 | Price(8) |
| 19 | 8 | Level 2 | Price(8) |
| 27 | 8 | Level 3 | Price(8) |

### `W` MWCB Status — 12 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 1 | Breached Level | `1`, `2` or `3` |

### `K` IPO Quoting Period Update — 28 bytes

| Offset | Size | Field | Notes |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Symbol |
| 19 | 4 | IPO Quotation Release Time | **Seconds** since midnight |
| 23 | 1 | IPO Quotation Release Qualifier | `A` anticipated, `C` cancelled/postponed |
| 24 | 4 | IPO Price | Price(4) |

### `J` LULD Auction Collar — 35 bytes

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Symbol |
| 19 | 4 | Auction Collar Reference Price | Price(4) |
| 23 | 4 | Upper Auction Collar Price | Price(4) |
| 27 | 4 | Lower Auction Collar Price | Price(4) |
| 31 | 4 | Auction Collar Extension | Integer |

### `h` Operational Halt — 21 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Symbol |
| 19 | 1 | Market Code | `Q` NASDAQ, `B` BX, `X` PSX |
| 20 | 1 | Operational Halt Action | `H` halted, `T` resumed |

## Order book messages (the important ones)

These seven types are the order book: only `A` and `F` carry the stock, side and price, and every later message refers to the order by its reference number alone.

### `A` Add Order — 36 bytes

A new resting order enters the book.

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer, unique for the day |
| 19 | 1 | Buy/Sell Indicator | `B` buy (bid), `S` sell (ask) |
| 20 | 4 | Shares | Integer |
| 24 | 8 | Stock | Alpha symbol |
| 32 | 4 | Price | Price(4) |

### `F` Add Order with MPID Attribution — 40 bytes

Same as `A`, plus the firm that placed it.

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–35 | 36 | Same as `A` |  |
| 36 | 4 | Attribution | Alpha MPID of the market participant |

### `E` Order Executed — 31 bytes

Part or all of a resting order traded at **its own price**.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer |
| 19 | 4 | Executed Shares | Integer |
| 23 | 8 | Match Number | Integer, unique ID of this trade |

Offsets add up: 11 (header) + 8 (ref) = 19; + 4 (shares) = 23; + 8 (match) = 31.

### `C` Order Executed with Price — 36 bytes

Part or all of a resting order traded at a **different price** (e.g. in an auction).

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer |
| 19 | 4 | Executed Shares | Integer |
| 23 | 8 | Match Number | Integer |
| 31 | 1 | Printable | `Y` counts toward volume, `N` doesn't |
| 32 | 4 | Execution Price | Price(4) |

### `X` Order Cancel — 23 bytes

Part of an order is cancelled; the rest stays in the book.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer |
| 19 | 4 | Cancelled Shares | Integer |

### `D` Order Delete — 19 bytes

The whole remaining order is removed.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer |

### `U` Order Replace — 35 bytes

The old order is removed and a new one is added with a **new reference number**, same stock and same side.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Original Order Reference Number | Integer |
| 19 | 8 | New Order Reference Number | Integer |
| 27 | 4 | Shares | Integer (new total, not a change) |
| 31 | 4 | Price | Price(4) |

### How each one changes the book

| Type | Book action |
| --- | --- |
| `A` / `F` | Store order {ref → stock, side, price, shares}; add shares to that price level |
| `E` / `C` | Look up ref; subtract executed shares from the order and its level; remove the order if 0 left |
| `X` | Look up ref; subtract cancelled shares from the order and its level; remove the order if 0 left |
| `D` | Look up ref; subtract all remaining shares from its level; remove the order |
| `U` | Look up old ref; remember stock and side; delete it; add new ref with new price and shares, same stock and side |

For `C`, the book level to reduce is the order's **stored** price, not the execution price in the message.

## Trade messages

These report trades that did not touch a visible resting order, so the book skips them; they matter only for volume and trade analysis.

### `P` Trade (non-cross) — 44 bytes

A match against a **hidden** (non-displayed) order. The hidden order was never added with `A`/`F`, so the visible book does not change.

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Order Reference Number | Integer (0 for hidden orders) |
| 19 | 1 | Buy/Sell Indicator | `B` / `S` |
| 20 | 4 | Shares | Integer |
| 24 | 8 | Stock | Alpha symbol |
| 32 | 4 | Price | Price(4) |
| 36 | 8 | Match Number | Integer |

### `Q` Cross Trade — 40 bytes

The single price print of an auction (opening, closing, IPO or halt cross).

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Shares | Integer (**8 bytes** here) |
| 19 | 8 | Stock | Alpha symbol |
| 27 | 4 | Cross Price | Price(4) |
| 31 | 8 | Match Number | Integer |
| 39 | 1 | Cross Type | `O` opening, `C` closing, `H` IPO/halt, `I` intraday/extended |

### `B` Broken Trade — 19 bytes

A previously reported trade was cancelled after the fact.

| Offset | Size | Field | Type |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Match Number | Integer: the `E`, `C`, `P` or `Q` trade being broken |

## Auction and other messages

These carry auction and special-listing information; the book skips all three.

### `I` NOII (Net Order Imbalance Indicator) — 50 bytes

Sent in the minutes before an opening or closing cross, showing the auction's imbalance.

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Paired Shares | Integer |
| 19 | 8 | Imbalance Shares | Integer |
| 27 | 1 | Imbalance Direction | `B` buy, `S` sell, `N` none, `O` insufficient orders, `P` paused |
| 28 | 8 | Stock | Alpha symbol |
| 36 | 4 | Far Price | Price(4) |
| 40 | 4 | Near Price | Price(4) |
| 44 | 4 | Current Reference Price | Price(4) |
| 48 | 1 | Cross Type | `O` opening, `C` closing, `H` IPO/halt, `A` extended trading close |
| 49 | 1 | Price Variation Indicator | `L` <1%, `1`–`9`, `A`, `B`, `C` bands, space = N/A |

### `N` Retail Price Improvement Indicator — 20 bytes

| Offset | Size | Field | Values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Alpha symbol |
| 19 | 1 | Interest Flag | `B` buy side, `S` sell side, `A` both, `N` none |

### `O` Direct Listing with Capital Raise Price Discovery — 48 bytes

| Offset | Size | Field | Type / values |
| --- | --- | --- | --- |
| 0–10 | 11 | Header |  |
| 11 | 8 | Stock | Alpha symbol |
| 19 | 1 | Open Eligibility Status | `N` not eligible, `Y` eligible |
| 20 | 4 | Minimum Allowable Price | Price(4) |
| 24 | 4 | Maximum Allowable Price | Price(4) |
| 28 | 4 | Near Execution Price | Price(4) |
| 32 | 8 | Near Execution Time | Integer timestamp (ns) |
| 40 | 4 | Lower Price Range Collar | Price(4) |
| 44 | 4 | Upper Price Range Collar | Price(4) |

`O` was added to ITCH 5.0 later (around 2020–2021), so older sample files such as 2019 days don't contain it.

## Worked example: decoding one Add Order

These 38 bytes mean: at 09:30:00, order #4567 was placed to BUY 100 shares of AAPL at $182.45.

```
00 24 41 00 0D 00 00 1F 1A CE D9 F0 00 00 00 00 00 00 00 11 D7
42 00 00 00 64 41 41 50 4C 20 20 20 20 00 1B D6 F4
```

| Bytes (hex) | Message offset | Field | Decoded |
| --- | --- | --- | --- |
| `00 24` | — | Length prefix | 36 → the message is the next 36 bytes |
| `41` | 0 | Message Type | `'A'` → Add Order layout |
| `00 0D` | 1 | Stock Locate | 13 |
| `00 00` | 3 | Tracking Number | 0 |
| `1F 1A CE D9 F0 00` | 5 | Timestamp | 34,200,000,000,000 ns = 09:30:00.000000000 |
| `00 00 00 00 00 00 11 D7` | 11 | Order Reference | 4567 |
| `42` | 19 | Buy/Sell | `'B'` = buy |
| `00 00 00 64` | 20 | Shares | 100 |
| `41 41 50 4C 20 20 20 20` | 24 | Stock | `"AAPL    "` |
| `00 1B D6 F4` | 32 | Price | 1,824,500 → $182.4500 |

(Offsets are from the start of the message, i.e. after the 2 length bytes.)

The next message would start right after the last byte (`F4`), with its own 2-byte length.

## What a full day looks like when decoded

A day starts with system events and about 8,000 stock directory messages, then hundreds of millions of order events between 04:00 and 20:00, with the heaviest bursts around the 09:30 open and 16:00 close. Values below are illustrative.

```
time              type  details
03:05:00.000      S     System Event 'O'  (start of messages)
03:05:00.012      R     locate=13  AAPL  round lot 100
03:05:00.012      R     locate=14  AMZN  round lot 100
   ... ~8,000 R messages, one per stock ...
04:00:00.000      S     System Event 'S'  (start of system hours, pre-market)
09:28:00.000      I     AAPL imbalance  BUY 12,000  near 182.44
09:30:00.000      S     System Event 'Q'  (start of market hours)
09:30:00.000      Q     AAPL opening cross  250,000 @ 182.45
09:30:00.000      A     ref=4567  AAPL  BUY  100 @ 182.4500
09:30:00.001      A     ref=4568  AAPL  SELL 200 @ 182.4700
09:30:00.003      E     ref=4567  executed 40           -> 60 left
09:30:00.004      X     ref=4568  cancelled 50          -> 150 left
09:30:00.009      U     ref=4568 -> ref=4590  150 @ 182.4600
09:30:00.010      D     ref=4567  deleted               -> gone
09:30:00.011      P     AAPL hidden trade  300 @ 182.45
   ... hundreds of millions more ...
16:00:00.000      S     System Event 'M'  (end of market hours)
20:00:00.000      S     System Event 'E'  (end of system hours)
20:05:00.000      S     System Event 'C'  (end of messages)
```

Rough mix of a typical day: `A` + `D` dominate (orders are mostly added and deleted without trading), followed by `U`, `E` and `X`. Trades (`E`, `C`, `P`) are a small fraction of all messages.

## Notes for building a parser and order book

The parser is "read the type byte, then read fixed offsets"; the hard part is the book remembering every live order, because later messages carry only the reference number.

**Parser**

- Map the file with `mmap` and walk it with the length prefix (see *File structure*).
- Keep every type's length and field offsets as `constexpr` constants; `static_assert` that the offsets add up to the length.
- Check `len == expected length` for each type you decode; a mismatch means corruption or a bug.
- Read integers with `memcpy` + byte swap; never cast the buffer to a struct (unaligned, strict aliasing).
- `switch` on the type byte; for types you don't need, just skip `len` bytes.
- First program to write: `itch_count`, which counts messages per type. Compare its totals with the summary table above.

**Order book**

- Store, per live order: stock locate, side, price, remaining shares, keyed by order reference.
- Keep per stock and side: total shares at each price level, plus best bid and best ask.
- Index books by Stock Locate (a small integer), not by symbol string.
- `U` gives a **new** reference number: delete the old order and insert the new one, keeping stock and side.
- `C` reduces the level at the order's stored price, not at the execution price.
- Invariants to test: best bid < best ask, no level with size ≤ 0, level size = sum of its orders' shares.

**Common mistakes**

- Forgetting the byte swap (100 shares read as 1,677,721,600).
- Treating the 2 length bytes as part of the message, so every offset is off by 2.
- Reading the stock symbol as a C string: it has no `\0`, just trailing spaces.
- Converting prices to `double`: keep them as integers.
- Confusing `h` (Operational Halt) with `H` (Stock Trading Action).

**Sources:** NASDAQ TotalView-ITCH 5.0 specification (nasdaqtrader.com → Technical Support → Specifications); sample data at `https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/`. Field tables here are from that spec; check the PDF if a sample file's lengths disagree.
