#pragma once

#include "types.hpp"
#include <optional>
#include <list>
#include <map>
#include <unordered_map>
#include <functional>
#include <algorithm>

namespace rialto
{
    struct OrderBook
    {
    private:
        struct PriceLevel {
            std::list<LimitOrder> orders;
            std::uint64_t total_quantity = 0;
        };

        struct OrderLocation {
            Side side;
            Price price;
            std::list<rialto::LimitOrder>::iterator order_it;
        };

        std::map<Price, PriceLevel> asks_;

        std::map<Price, PriceLevel, std::greater<Price>> bids_;

        std::unordered_map<OrderKey, OrderLocation, OrderKeyHash> order_index_;

    public:
        OrderBook() = default;

        OrderBook(const OrderBook&) = delete;

        OrderBook& operator=(const OrderBook&) = delete;

        bool empty() const {
            return bids_.empty() && asks_.empty();
        }

        bool addOrder(const LimitOrder &order) {
            auto it = order_index_.find(order.key);
            if(it != order_index_.end()) return false;

            if(order.side == Side::Buy) {
                PriceLevel& level = bids_[order.price];
                auto order_it = level.orders.insert(level.orders.end(), order);
                order_index_[order_it->key] = {order_it->side, order_it->price, order_it};
                level.total_quantity += order.quantity;
            }

            else {
                PriceLevel& level = asks_[order.price];
                auto order_it = level.orders.insert(level.orders.end(), order);
                order_index_[order_it->key] = {order_it->side, order_it->price, order_it};
                level.total_quantity += order.quantity;
            }

            return true;
        }

        std::optional<Price> bestAsk() const {
            std::optional<Price> best_ask;

            if(asks_.empty()) return best_ask;

            best_ask = asks_.begin() -> first;

            return best_ask;
        }

        std::optional<Price> bestBid() const {
            std::optional<Price> best_bid;

            if(bids_.empty()) return best_bid;

            best_bid = bids_.begin() -> first;

            return best_bid;
        }

        std::uint64_t askQuantityAt(Price price) const {
            auto it = asks_.find(price);

            if(it == asks_.end()) return 0;

            return (*it).second.total_quantity;
        }

        bool cancelOrder(const OrderKey& key) {
            auto location_it = order_index_.find(key);
            if(location_it == order_index_.end()) return false;

            OrderLocation location = location_it->second;

            auto erase_from = [&](auto& levels) {
                auto level_it = levels.find(location.price);

                if(level_it == levels.end()) return false;

                PriceLevel& level = (*level_it).second;

                level.total_quantity -= location.order_it->quantity;
                order_index_.erase(location_it);
                level.orders.erase(location.order_it);
                if(level.orders.empty()) levels.erase(level_it);

                return true;
            };

            if(location.side == Side::Buy) return erase_from(bids_);
            else return erase_from(asks_);
        }

        bool hasOrder(const OrderKey& key) const {
            return order_index_.contains(key);
        }

        bool wouldCross(const LimitOrder& order) const {
            if(order.side == Side::Buy) {
                auto best_ask = bestAsk();
                if(!best_ask.has_value()) return false;
                if(order.price >= best_ask.value()) return true;
            } else {
                auto best_bid = bestBid();
                if(!best_bid.has_value()) return false;
                if(order.price <= best_bid.value()) return true;
            }
            return false;
        }


        std::optional<Trade> previewBuyTrade(const LimitOrder& order) const {
            std::optional<Trade> trade;

            if(order.side == Side::Buy && wouldCross(order)) {
                if(asks_.empty()) return trade;

                LimitOrder sell_order =  *(asks_.begin()->second.orders.begin());

                trade = {order.key, sell_order.key, std::min(order.quantity, sell_order.quantity), sell_order.price};
            }

            return trade;
        }

        std::optional<Trade> matchBuyOnce(LimitOrder& order) {
            std::optional<Trade> trade = previewBuyTrade(order);

            if(trade.has_value()) {
                if(trade.value().quantity == 0) return std::nullopt;
                PriceLevel& level = asks_.begin()->second;
                order.quantity -= trade.value().quantity;
                level.orders.begin()->quantity -= trade.value().quantity;
                level.total_quantity -= trade.value().quantity;
                if(level.orders.begin()->quantity == 0) {
                    order_index_.erase(trade.value().sell_key);
                    level.orders.erase(level.orders.begin());
                }
                if(level.orders.empty()) asks_.erase(asks_.begin()); 
            }

            return trade;
        }
    };
}