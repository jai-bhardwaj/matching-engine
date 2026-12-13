#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cassert>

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
    } else {
      return match_sell(std::move(order));
    }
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

Order make(std::uint64_t id, Side side, std::int64_t price, std::uint32_t qty) {
  return Order{id, 1, side, Status::Pending, price, qty, qty, 0};
}

Side perf_side(std::uint64_t x) {
  if (x % 2) {
    return Side::Buy;
  } else {
    return Side::Sell;
  }
}

std::vector<Order> make_n(std::uint64_t count) {
  std::vector<Order> orders(count);
  while (count--) {
    orders[count] =
        make(count, perf_side(count), 100 + count % 10, 1 + count % 10);
  }
  return orders;
}

int main() {
  // 1. Add: order rests, no trade
  {
    OrderBook book;
    auto t = book.submit_order(make(1, Side::Buy, 100, 10));
    assert(t.empty());
    assert(book.best_bid() == 100);
    assert(!book.best_ask());
  }
  // 2. Full match at resting price
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 10));
    auto t = book.submit_order(make(2, Side::Buy, 105, 10));
    assert(t.size() == 1);
    assert(t[0].buy_id == 2 && t[0].sell_id == 1);
    assert(t[0].price == 100 && t[0].qty == 10);
    assert(!book.best_bid() && !book.best_ask());
  }
  // 3. Partial fill: rest of buy stays on bids
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 4));
    auto t = book.submit_order(make(2, Side::Buy, 100, 10));
    assert(t.size() == 1 && t[0].qty == 4);
    assert(book.best_bid() == 100);
    assert(!book.best_ask());
  }
  // 4. Price-time priority: older order fills first
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 5));
    book.submit_order(make(2, Side::Sell, 100, 5));
    auto t = book.submit_order(make(3, Side::Buy, 100, 5));
    assert(t.size() == 1 && t[0].sell_id == 1);
  }
  // 5. Walk several levels, cheapest first
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 101, 5));
    book.submit_order(make(2, Side::Sell, 100, 5));
    auto t = book.submit_order(make(3, Side::Buy, 101, 8));
    assert(t.size() == 2);
    assert(t[0].price == 100 && t[0].qty == 5);
    assert(t[1].price == 101 && t[1].qty == 3);
    assert(book.best_ask() == 101);
  }
  // 6. No cross: prices don't meet
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 101, 5));
    auto t = book.submit_order(make(2, Side::Buy, 100, 5));
    assert(t.empty());
    assert(book.best_bid() == 100 && book.best_ask() == 101);
  }
  // 7. Cancel
  {
    OrderBook book;
    book.submit_order(make(1, Side::Buy, 100, 10));
    assert(book.cancel_order(1));
    assert(!book.best_bid());
    assert(!book.cancel_order(1));
    assert(!book.cancel_order(99));
  }
  // 8. Cancel after full fill fails
  {
    OrderBook book;
    book.submit_order(make(1, Side::Sell, 100, 5));
    book.submit_order(make(2, Side::Buy, 100, 5));
    assert(!book.cancel_order(1));
  }
  std::cout << "All tests passed\n";

  {
    OrderBook perf_book;
    std::vector<Order> orders_1m = make_n(1000000);
    std::vector<Order> orders_10m = make_n(10000000);
    std::vector<Order> orders_50m = make_n(50000000);
    std::vector<Order> orders_100m = make_n(100000000);

    // 1 million
    auto start = std::chrono::steady_clock::now();

    for (auto order : orders_1m) {
      perf_book.submit_order(order);
    }

    auto end = std::chrono::steady_clock::now();

    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start)
                  .count();

    std::cout << orders_1m.size() << "\t" << ms << "\n";

    // 10 million
    auto start1 = std::chrono::steady_clock::now();

    for (auto order : orders_10m) {
      perf_book.submit_order(order);
    }

    auto end1 = std::chrono::steady_clock::now();

    auto ms1 =
        std::chrono::duration_cast<std::chrono::milliseconds>(end1 - start1)
            .count();

    std::cout << orders_10m.size() << "\t" << ms1 << "\n";

    // 50 million
    auto start2 = std::chrono::steady_clock::now();

    for (auto order : orders_50m) {
      perf_book.submit_order(order);
    }

    auto end2 = std::chrono::steady_clock::now();

    auto ms2 =
        std::chrono::duration_cast<std::chrono::milliseconds>(end2 - start2)
            .count();

    std::cout << orders_50m.size() << "\t" << ms2 << "\n";

    // 100 million
    auto start3 = std::chrono::steady_clock::now();

    for (auto order : orders_100m) {
      perf_book.submit_order(order);
    }

    auto end3 = std::chrono::steady_clock::now();

    auto ms3 =
        std::chrono::duration_cast<std::chrono::milliseconds>(end3 - start3)
            .count();

    std::cout << orders_100m.size() << "\t" << ms3 << "\n";
  }
  return 0;
}
