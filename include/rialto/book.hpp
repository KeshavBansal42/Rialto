#pragma once

#include "types.hpp"
#include <vector>
#include <optional>
#include <list>
#include <map>

namespace rialto
{
    struct OrderBook
    {
    private:
        std::vector<LimitOrder> orders_;

        struct PriceLevel {
            std::list<LimitOrder> orders;
            std::uint64_t total_quantity = 0;
        };

        std::map<Price, PriceLevel> asks_;

    public:
        bool empty() const {
            return orders_.empty() && asks_.empty();
        }

        void addOrder(const LimitOrder &order) {
            if(order.side == Side::Buy) orders_.push_back(order);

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
    };
}