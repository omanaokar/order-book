#include "Orderbook.h"

#include <algorithm>
#include <iterator>
#include <numeric>

Orderbook::Orderbook() = default;
Orderbook::~Orderbook() = default;

bool Orderbook::CanMatch(Side side, Price price) const {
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

Trades Orderbook::MatchOrders() {
  Trades trades;
  trades.reserve(orders_.size());

  while (true) {
    if (bids_.empty() || asks_.empty()) {
      break;
    }

    auto &[bidPrice, bids] = *bids_.begin();
    auto &[askPrice, asks] = *asks_.begin();

    if (bidPrice < askPrice)
      break;

    while (!bids.empty() && !asks.empty()) {
      auto bid = bids.front();
      auto ask = asks.front();

      Quantity quantity =
          std::min(bid->GetRemainingQuantity(), ask->GetRemainingQuantity());

      bid->Fill(quantity);
      ask->Fill(quantity);

      trades.push_back(
          Trade{TradeInfo{bid->GetOrderId(), bid->GetPrice(), quantity},
                TradeInfo{ask->GetOrderId(), ask->GetPrice(), quantity}});

      if (bid->IsFilled()) {
        bids.pop_front();
        orders_.erase(bid->GetOrderId());
      }

      if (ask->IsFilled()) {
        asks.pop_front();
        orders_.erase(ask->GetOrderId());
      }
    }

    // erase empty price levels only after we're done using bids and asks
    if (bids.empty())
      bids_.erase(bids_.begin());

    if (asks.empty())
      asks_.erase(asks_.begin());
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

Trades Orderbook::AddOrder(OrderPointer order) {
  if (orders_.contains(order->GetOrderId()))
    return {};

  if (order->GetOrderType() == OrderType::Market) {
    if (order->GetSide() == Side::Buy && !asks_.empty()) {
      const auto &[worstAsk, _] = *asks_.rbegin();
      order->ToGoodTillCancel(worstAsk);
    } else if (order->GetSide() == Side::Sell && !bids_.empty()) {
      const auto &[worstBid, _] = *bids_.rbegin();
      order->ToGoodTillCancel(worstBid);
    } else
      return {};
  }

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

  orders_.insert({order->GetOrderId(), OrderEntry{order, iterator}});
  return MatchOrders();
}

void Orderbook::CancelOrder(OrderId orderId) {
  if (!orders_.contains(orderId)) {
    return;
  }

  const auto [order, orderIterator] = orders_.at(orderId);
  orders_.erase(orderId);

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
    if (orders.empty()) {
      bids_.erase(price);
    }
  }
}

Trades Orderbook::ModifyOrder(OrderModify order) {
  if (!orders_.contains(order.GetOrderId())) {
    return {};
  }

  const auto [existingOrder, _] = orders_.at(order.GetOrderId());
  CancelOrder(order.GetOrderId());
  return AddOrder(order.ToOrderPointer(existingOrder->GetOrderType()));
}

std::size_t Orderbook::Size() const { return orders_.size(); }

OrderbookLevelInfos Orderbook::GetOrderInfos() const {
  LevelInfos bidInfos, askInfos;
  bidInfos.reserve(orders_.size());
  askInfos.reserve(orders_.size());

  auto CreateLevelInfos = [](Price price, const OrderPointers &orders) {
    return LevelInfo{
        price,
        std::accumulate(orders.begin(), orders.end(), (Quantity)0,
                        [](std::size_t runningSum, const OrderPointer &order) {
                          return runningSum + order->GetRemainingQuantity();
                        })};
  };

  for (const auto &[price, order] : bids_)
    bidInfos.push_back(CreateLevelInfos(price, order));

  for (const auto &[price, order] : asks_)
    askInfos.push_back(CreateLevelInfos(price, order));

  return OrderbookLevelInfos{bidInfos, askInfos};
}
