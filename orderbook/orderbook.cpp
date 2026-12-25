#include <cmath>
#include <ctime>
#include <deque>
#include <format>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <stack>
#include <string>
#include <tuple>
#include <unordered_map>
#include <variant>
#include <vector>

enum class OrderType { GoodTillCancel, FillAndKill };

enum class Side { Buy, Sell };

using Price = std::int32_t;
using Quantity = std::uint32_t;
using OrderId = std::uint64_t;

struct LevelInfo {
  Price price_;
  Quantity quantity_;
};

using LevelInfos = std::vector<LevelInfo>;

class OrderBookLevelInfos {
public:
  OrderBookLevelInfos(const LevelInfos &bids, const LevelInfos &asks)
      : bids_{bids}, asks_{asks} {}
  const LevelInfos &GetBids() const { return bids_; }
  const LevelInfos &GetAsks() const { return asks_; }

private:
  LevelInfos bids_;
  LevelInfos asks_;
};

class Order {
public:
  Order(OrderType orderType, OrderId orderId, Side side, Price price,
        Quantity quantity)
      : orderType_{orderType}, orderId_{orderId}, side_{side}, price_{price},
        initialQuantity_{quantity}, remainingQuantity_{quantity} {}

  OrderId GetOrderId() const { return orderId_; }
  Side GetSide() const { return side_; }
  Price GetPrice() const { return price_; }
  OrderType GetOrderType() const { return orderType_; }
  Quantity GetInitialQuantity() const { return initialQuantity_; }
  Quantity GetRemainingQuantity() const { return remainingQuantity_; }
  Quantity GetFilledQuantity() const {
    return GetInitialQuantity() - GetRemainingQuantity();
  }
  bool isFilled() const { return GetRemainingQuantity() == 0; }
  void Fill(Quantity quantity) {
    if (quantity > GetRemainingQuantity())
      throw std::logic_error(std::format(
          "Order ({}) cannot be filled for than its remaining quantity.",
          GetOrderId()));

    remainingQuantity_ -= quantity;
  }

private:
  OrderType orderType_;
  OrderId orderId_;
  Side side_;
  Price price_;
  Quantity initialQuantity_;
  Quantity remainingQuantity_;
};

using OrderPointer = std::shared_ptr<Order>;
using OrderPointers = std::list<OrderPointer>;

class OrderModify {
public:
  OrderModify(OrderId orderId, Side side, Price price, Quantity quantity)
      : orderId_{orderId}, side_{side}, price_{price}, quantity_{quantity} {}

  OrderId GetOrderId() const { return orderId_; }
  Side GetSide() const { return side_; }
  Price GetPrice() const { return price_; }
  Quantity GetQuantity() const { return quantity_; }

  OrderPointer ToOrderPointer(OrderType type) const {
    return std::make_shared<Order>(type, GetOrderId(), GetSide(), GetPrice(),
                                   GetQuantity());
  }

private:
  OrderId orderId_;
  Side side_;
  Price price_;
  Quantity quantity_;
};

struct TradeInfo {
  OrderId orderId_;
  Price price_;
  Quantity quantity_;
};

class Trade {
public:
  Trade(const TradeInfo &bidTrade, const TradeInfo &askTrade)
      : bidTrade_{bidTrade}, askTrade_{askTrade} {}

  const TradeInfo &GetBidTrade() const { return bidTrade_; }
  const TradeInfo &GetAskTrade() const { return askTrade_; }

private:
  TradeInfo bidTrade_;
  TradeInfo askTrade_;
};

using Trades = std::vector<Trade>;

class Orderbook {
private:
  struct OrderEntry {
    OrderPointer order_{nullptr};
    OrderPointers::iterator location_;
  };

  std::map<Price, OrderPointers, std::greater<Price>> bids_;
  std::map<Price, OrderPointers, std::less<Price>> asks_;
  std::unordered_map<OrderId, OrderEntry> order_;

  bool CanMatch(Side side, Price price) const {
    if (side == Side::Buy) {
      if (asks_.empty())
        return false;

      const auto &[bestAsk, _] = *asks_.begin();
      return price >= bestAsk;
    } else {
      if (bids_.empty())
        return false;

      const auto &[bestBid, _] = *bids_.begin();
      return price <= bestBid;
    }
  }

  Trades MatchOrders() {
    Trades trades;
    trades.reserve(order_.size());

    while (true) {
      if (bids_.empty() || asks_.empty()) {
        break;
      }

      auto &[bidPrice, bids] = *bids_.begin();
      auto &[askPrice, asks] = *asks_.begin();

      if (bidPrice < askPrice)
        break;

      while (bids.size() && asks.size()) {
        auto &bid = bids.front();
        auto &ask = asks.front();

        Quantity quantity =
            std::min(bid->GetRemainingQuantity(), ask->GetRemainingQuantity());

        bid->Fill(quantity);

        ask->Fill(quantity);

        if (bid->isFilled()) {
          bids.pop_front();
          order_.erase(bid->GetOrderId());
        }

        if (ask->isFilled()) {
          asks.pop_front();
          order_.erase(ask->GetOrderId());
        }

        if (bids.empty()) {
          bids_.erase(bidPrice);
        }

        if (asks.empty()) {
          asks_.erase(askPrice);
        }

        trades.push_back(
            Trade{TradeInfo{bid->GetOrderId(), bid->GetPrice(), quantity},
                  TradeInfo{ask->GetOrderId(), ask->GetPrice(), quantity}});
      }
    }

    if (!bids_.empty()) {
      auto &[_, bids] = *bids_.begin();
      auto &order = bids.front();
      if (order->GetOrderType() == OrderType::FillAndKill)
        CancelOrder(order->GetOrderId());
    };

    if (!asks_.empty()) {
      auto &[_, asks] = *asks_.begin();
      auto &order = asks.front();
      if (order->GetOrderType() == OrderType::FillAndKill)
        CancelOrder(order->GetOrderId());
    };

    return trades;
  }

public:
  Trades AddOrder(OrderPointer order) {
    if (order_.contains(order->GetOrderId()))
      return {};

    if (order->GetOrderType() == OrderType::FillAndKill &&
        !CanMatch(order->GetSide(), order->GetPrice()))
      return {};

    OrderPointers::iterator iterator;

    if (order->GetSide() == Side::Buy) {
      auto &orders = bids_[order->GetPrice()];
      orders.push_back(order);
      iterator = std::next(orders.begin(), orders.size() - 1);
    } else {
      auto &orders = asks_[order->GetPrice()];
      orders.push_back(order);
      iterator = std::next(orders.begin(), orders.size() - 1);
    }

    order_.insert({order->GetOrderId(), OrderEntry{order, iterator}});
    return MatchOrders();
  }

  void CancelOrder(OrderId orderId) {
    if (!order_.contains(orderId)) {
      return;
    }

    const auto [order, orderIterator] = order_.at(orderId);
    order_.erase(orderId);

    if (order->GetSide() == Side::Sell) {
      auto price = order->GetPrice();
      auto &orders = asks_.at(price);
      orders.erase(orderIterator);
      if (orders.empty()) {
        asks_.erase(price);
      }
    } else {
      auto price = order->GetPrice();
      auto &orders = bids_.at(price);
      orders.erase(orderIterator);
      if (order_.empty()) {
        bids_.erase(price);
      }
    }
  }

  Trades ModifyOrder(OrderModify order) {
    if (!order_.contains(order.GetOrderId())) {
      return {};
    }

    const auto [existingOrder, _] = order_.at(order.GetOrderId());
    CancelOrder(order.GetOrderId());
    return AddOrder(order.ToOrderPointer(existingOrder->GetOrderType()));
  }

  std::size_t Size() const { return order_.size(); }

  OrderBookLevelInfos GetOrderInfos() const {
    LevelInfos bidInfos, askInfos;
    bidInfos.reserve(order_.size());
    askInfos.reserve(order_.size());

    auto CreateLevelInfos = [](Price price, const OrderPointers &orders) {
      return LevelInfo{
          price, std::accumulate(
                     orders.begin(), orders.end(), (Quantity)0,
                     [](std::size_t runningSum, const OrderPointer &order) {
                       return runningSum + order->GetRemainingQuantity();
                     })};
    };

    for (const auto &[price, order] : bids_)
      bidInfos.push_back(CreateLevelInfos(price, order));

    for (const auto &[price, order] : asks_)
      askInfos.push_back(CreateLevelInfos(price, order));

    return OrderBookLevelInfos{bidInfos, askInfos};
  }
};

int main() {
  Orderbook orderbook;
  const OrderId orderId = 1;
  orderbook.AddOrder(std::make_shared<Order>(OrderType::GoodTillCancel, orderId,
                                             Side::Buy, 100, 10));
  std::cout << orderbook.Size() << std::endl;
  orderbook.CancelOrder(orderId);
  std::cout << orderbook.Size() << std::endl;
  return 0;
}
