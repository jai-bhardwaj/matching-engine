#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// ===================== Types =====================

enum class Side { Buy, Sell };
enum class Status { Filled, PartiallyFilled, Pending, Cancelled };

struct Order {
  std::uint64_t order_id;
  std::uint64_t account_id;
  Side side;
  Status status;
  std::int64_t price; // in ticks, e.g. paise
  std::uint32_t original_qty;
  std::uint32_t remaining_qty;
  std::uint64_t timestamp;
};

struct PriceLevel {
  std::int64_t price;
  std::list<Order> orders;
};

struct Trade {
  std::uint64_t buy_id;
  std::uint64_t sell_id;
  std::int64_t price;
  std::uint32_t qty;
};

// ===================== Order book =====================

struct OrderBook {
  std::map<std::int64_t, PriceLevel, std::greater<std::int64_t>> bids;
  std::map<std::int64_t, PriceLevel> asks;
  std::unordered_map<std::uint64_t, std::list<Order>::iterator> orders_by_id;

  std::optional<std::int64_t> best_bid() const {
    if (!bids.empty()) {
      return bids.begin()->first;
    }
    return std::nullopt;
  }

  std::optional<std::int64_t> best_ask() const {
    if (!asks.empty()) {
      return asks.begin()->first;
    }
    return std::nullopt;
  }

  void add_order(Order order) {
    std::uint64_t id = order.order_id;
    if (order.side == Side::Buy) {
      PriceLevel &level = bids[order.price];
      level.price = order.price;
      level.orders.push_back(std::move(order));
      orders_by_id[id] = std::prev(level.orders.end());
    } else {
      PriceLevel &level = asks[order.price];
      level.price = order.price;
      level.orders.push_back(std::move(order));
      orders_by_id[id] = std::prev(level.orders.end());
    }
  }

  std::vector<Trade> match_buy(Order bid) {
    std::vector<Trade> trades;
    while (bid.remaining_qty > 0 && !asks.empty() && best_ask() <= bid.price) {
      PriceLevel &level = asks.begin()->second;
      Order &ask = level.orders.front();
      std::uint32_t order_qty = std::min(bid.remaining_qty, ask.remaining_qty);

      bid.remaining_qty -= order_qty;
      ask.remaining_qty -= order_qty;

      trades.push_back(Trade{bid.order_id, ask.order_id, ask.price, order_qty});

      if (ask.remaining_qty == 0) {
        orders_by_id.erase(ask.order_id);
        level.orders.pop_front();
        if (level.orders.empty()) {
          asks.erase(asks.begin());
        }
      }
    }
    if (bid.remaining_qty > 0) {
      add_order(std::move(bid));
    }
    return trades;
  }

  std::vector<Trade> match_sell(Order ask) {
    std::vector<Trade> trades;
    while (ask.remaining_qty > 0 && !bids.empty() && best_bid() >= ask.price) {
      PriceLevel &level = bids.begin()->second;
      Order &bid = level.orders.front();
      std::uint32_t order_qty = std::min(ask.remaining_qty, bid.remaining_qty);

      ask.remaining_qty -= order_qty;
      bid.remaining_qty -= order_qty;

      trades.push_back(Trade{bid.order_id, ask.order_id, bid.price, order_qty});

      if (bid.remaining_qty == 0) {
        orders_by_id.erase(bid.order_id);
        level.orders.pop_front();
        if (level.orders.empty()) {
          bids.erase(bids.begin());
        }
      }
    }
    if (ask.remaining_qty > 0) {
      add_order(std::move(ask));
    }
    return trades;
  }

  std::vector<Trade> submit_order(Order order) {
    if (order.side == Side::Buy) {
      return match_buy(std::move(order));
    }
    return match_sell(std::move(order));
  }

  bool cancel_order(std::uint64_t order_id) {
    auto it = orders_by_id.find(order_id);
    if (it == orders_by_id.end()) {
      return false;
    }
    auto o_it = it->second;
    std::int64_t price = o_it->price;
    if (o_it->side == Side::Buy) {
      PriceLevel &level = bids[price];
      level.orders.erase(o_it);
      if (level.orders.empty()) {
        bids.erase(price);
      }
    } else {
      PriceLevel &level = asks[price];
      level.orders.erase(o_it);
      if (level.orders.empty()) {
        asks.erase(price);
      }
    }
    orders_by_id.erase(it);
    return true;
  }
};

// ===================== Helpers =====================

Order make(std::uint64_t id, Side side, std::int64_t price, std::uint32_t qty) {
  return Order{id, 1, side, Status::Pending, price, qty, qty, 0};
}

Side perf_side(std::uint64_t x) { return (x % 2) ? Side::Buy : Side::Sell; }

std::vector<Order> make_n(std::uint64_t count) {
  std::vector<Order> orders;
  orders.reserve(count);
  for (std::uint64_t i = 0; i < count; ++i) {
    orders.push_back(make(i, perf_side(i), 100 + i % 10, 1 + i % 10));
  }
  return orders;
}

void pass(std::string_view name) {
  std::cout << std::format("  PASS  {}\n", name);
}

// ===================== Tests =====================

void run_tests() {
  std::cout << "Tests\n";
  {
    OrderBook book;
    auto t = book.submit_order(make(1, Side::Buy, 100, 10));
    assert(t.empty());
    assert(book.best_bid() == 100);
    assert(!book.best_ask());
    pass("add: order rests, no trade");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 10));
    auto t = book.submit_order(make(2, Side::Buy, 105, 10));
    assert(t.size() == 1);
    assert(t[0].buy_id == 2 && t[0].sell_id == 1);
    assert(t[0].price == 100 && t[0].qty == 10);
    assert(!book.best_bid() && !book.best_ask());
    pass("full match at resting price");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 4));
    auto t = book.submit_order(make(2, Side::Buy, 100, 10));
    assert(t.size() == 1 && t[0].qty == 4);
    assert(book.best_bid() == 100);
    assert(!book.best_ask());
    pass("partial fill, rest stays on book");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 5));
    book.submit_order(make(2, Side::Sell, 100, 5));
    auto t = book.submit_order(make(3, Side::Buy, 100, 5));
    assert(t.size() == 1 && t[0].sell_id == 1);
    pass("price-time priority (FIFO)");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 101, 5));
    book.submit_order(make(2, Side::Sell, 100, 5));
    auto t = book.submit_order(make(3, Side::Buy, 101, 8));
    assert(t.size() == 2);
    assert(t[0].price == 100 && t[0].qty == 5);
    assert(t[1].price == 101 && t[1].qty == 3);
    assert(book.best_ask() == 101);
    pass("walks several levels, cheapest first");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 101, 5));
    auto t = book.submit_order(make(2, Side::Buy, 100, 5));
    assert(t.empty());
    assert(book.best_bid() == 100 && book.best_ask() == 101);
    pass("no cross when prices don't meet");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Buy, 100, 10));
    assert(book.cancel_order(1));
    assert(!book.best_bid());
    assert(!book.cancel_order(1));
    assert(!book.cancel_order(99));
    pass("cancel");
  }
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 5));
    book.submit_order(make(2, Side::Buy, 100, 5));
    assert(!book.cancel_order(1));
    pass("cancel after full fill fails");
  }
  std::cout << "All tests passed\n\n";
}

// ===================== Benchmark =====================

void run_benchmark(std::uint64_t n) {
  std::vector<Order> orders = make_n(n); // built before timing
  OrderBook book;                        // fresh book per size

  auto start = std::chrono::steady_clock::now();
  for (const Order &order : orders) {
    book.submit_order(order);
  }
  auto end = std::chrono::steady_clock::now();

  auto ns =
      std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
  double ms = ns / 1e6;
  double ns_per_order = static_cast<double>(ns) / n;
  double m_per_sec = 1000.0 / ns_per_order; // million orders per second

  std::cout << std::format("{:>12} {:>10.1f} {:>10.1f} {:>10.2f}\n", n, ms,
                           ns_per_order, m_per_sec);
}

int main() {
  run_tests();

  std::cout << "Benchmark\n";
  std::cout << std::format("{:>12} {:>10} {:>10} {:>10}\n", "Orders",
                           "Total ms", "ns/order", "M/sec");
  for (std::uint64_t n :
       {1'000'000ULL, 10'000'000ULL, 50'000'000ULL, 100'000'000ULL}) {
    run_benchmark(n);
  }
  return 0;
}
