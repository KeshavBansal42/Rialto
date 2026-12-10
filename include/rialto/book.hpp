#pragma once

#include "types.hpp"
#include <optional>
#include <list>
#include <map>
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

        std::map<Price, PriceLevel> asks_;

        std::map<Price, PriceLevel, std::greater<Price>> bids_;

    public:
        bool empty() const {
            return bids_.empty() && asks_.empty();
        }

        void addOrder(const LimitOrder &order) {
            if(order.side == Side::Buy) {
                PriceLevel& level = bids_[order.price];
                level.orders.push_back(order);
                level.total_quantity += order.quantity;
            }

            else {
                PriceLevel& level = asks_[order.price];
                level.orders.push_back(order);
                level.total_quantity += order.quantity;
            }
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

        bool cancelAsk(Price price, const OrderKey& key) {
            auto level_it = asks_.find(price);

            if(level_it == asks_.end()) return false;

            PriceLevel& level = (*level_it).second;

            for(auto order_it = level.orders.begin(); order_it != level.orders.end(); order_it++) {
                if((*order_it).key == key) {
                    level.total_quantity -= (*order_it).quantity;
                    level.orders.erase(order_it);
                    if(level.orders.empty()) {
                        asks_.erase(price);
                    }
                    return true;
                }
            }
            
            return false;
        }
    };
}