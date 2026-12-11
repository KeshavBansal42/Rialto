#pragma once

#include "types.hpp"
#include <optional>
#include <list>
#include <map>
#include <unordered_map>
#include <functional>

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

        bool cancelAsk(const OrderKey& key) {
            auto location_it = order_index_.find(key);
            if(location_it == order_index_.end()) return false;

            OrderLocation location = location_it->second;
            if(location.side == Side::Buy) return false;

            auto level_it = asks_.find(location.price);

            if(level_it == asks_.end()) return false;

            PriceLevel& level = (*level_it).second;

            level.total_quantity -= location.order_it->quantity;
            order_index_.erase(location_it);
            level.orders.erase(location.order_it);
            if(level.orders.empty()) asks_.erase(level_it);
            
            return true;
        }

        bool cancelBid(const OrderKey& key) {
            auto location_it = order_index_.find(key);
            if(location_it == order_index_.end()) return false;

            OrderLocation location = location_it->second;
            if(location.side == Side::Sell) return false;

            auto level_it = bids_.find(location.price);

            if(level_it == bids_.end()) return false;

            PriceLevel& level = (*level_it).second;

            level.total_quantity -= location.order_it->quantity;
            order_index_.erase(location_it);
            level.orders.erase(location.order_it);
            if(level.orders.empty()) bids_.erase(level_it);

            return true;
        }

        bool hasOrder(const OrderKey& key) const {
            return order_index_.contains(key);
        }
    };
}