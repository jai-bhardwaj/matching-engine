# order-book

A limit order book and matching engine in modern C++ (C++23), with price-time priority. Single file, no dependencies beyond the standard library.

## Features

- Limit orders on both sides (buy and sell)
- Price-time priority: best price first, then first-in-first-out within a price level
- Partial fills, with any unfilled quantity resting on the book
- Trades execute at the resting order's price
- Cancel by order id
- Best bid and best ask queries
- Assert-based tests and a throughput benchmark built into `main`

## Design

An order carries `order_id`, `account_id`, `side`, `status`, `price`, `original_qty`, `remaining_qty` and `timestamp`. Prices are integer ticks (`int64_t`, e.g. paise), so there is no floating-point rounding.

| Structure | Type | Purpose |
|---|---|---|
| `bids` | `std::map<int64_t, PriceLevel, std::greater<>>` | Buy levels, highest price first |
| `asks` | `std::map<int64_t, PriceLevel>` | Sell levels, lowest price first |
| `PriceLevel` | `std::list<Order>` | FIFO queue of orders at one price |
| `orders_by_id` | `std::unordered_map<uint64_t, std::list<Order>::iterator>` | Jump straight to an order for cancel |

`submit_order` routes by side to `match_buy` or `match_sell`. These walk the opposite side from the best price while prices cross, fill against the front order of each level, remove filled orders and empty levels, and rest any leftover quantity with `add_order`. Each fill is returned as a `Trade { buy_id, sell_id, price, qty }`.

### Complexity

P = number of price levels on one side.

| Operation | Cost |
|---|---|
| Best bid / best ask | O(1) |
| Add (rest an order) | O(log P) |
| Cancel | O(log P) to find the level, O(1) to unlink the order |
| Match | O(1) per fill, amortized O(1) to drop an emptied level |

## Build and run

```bash
g++ -std=c++23 -O2 main.cpp -o ob && ./ob
```

Do not build with `-DNDEBUG`: the tests use `assert`, which that flag turns off.

## Tests

`run_tests()` in `main.cpp` runs 8 cases, each on a fresh book:

| # | Test | Checks |
|---|---|---|
| 1 | Add | A non-crossing order rests and makes no trade |
| 2 | Full match | Buy at 105 fills a sell at 100; trade price is 100 |
| 3 | Partial fill | Buy 10 against sell 4: trade of 4, the rest of the buy stays on the book |
| 4 | FIFO priority | Two sells at the same price: the earlier one fills first |
| 5 | Multi-level walk | Buy 8 at 101 takes 5 at 100, then 3 at 101 |
| 6 | No cross | Buy at 100 vs sell at 101: no trade, both rest |
| 7 | Cancel | Cancel succeeds once; a second cancel or an unknown id returns false |
| 8 | Cancel after fill | A fully filled order cannot be cancelled |

## Benchmark

`run_benchmark(n)` builds `n` orders before timing, then times only the `submit_order` loop on a fresh book. Orders alternate sell and buy, prices cycle 100 to 109 ticks, quantities cycle 1 to 10.

Machine: MacBook Air (M1). Flags: `-std=c++23 -O2`.

| Orders | Total ms | ns/order | M orders/sec |
|---:|---:|---:|---:|
| 1,000,000 | 125.0 | 125.0 | 8.00 |
| 10,000,000 | 1,224.3 | 122.4 | 8.17 |
| 50,000,000 | 7,012.2 | 140.2 | 7.13 |
| 100,000,000 | 16,117.2 | 161.2 | 6.20 |

The slowdown at 50M and 100M comes mainly from the input itself: each `Order` is 48 bytes, so 100M orders is about 4.8 GB, which falls out of cache.

## Limitations

- Limit orders only (no market, IOC or FOK orders)
- Single-threaded
- `status` and `timestamp` are stored but not updated by the engine; time priority comes from the FIFO order of each level
- Duplicate order ids are not rejected

## Possible next steps

- Memory pool for list nodes, to avoid a heap allocation per order
- Flat array of price levels instead of `std::map` for a bounded price range
- Multi-threaded gateway feeding the single-threaded matching core

## License

MIT
