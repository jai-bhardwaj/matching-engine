#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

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

int main() { return 0; }
