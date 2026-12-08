#pragma once

#include "types.hpp"
#include <vector>
#include <optional>

namespace rialto
{
    struct OrderBook
    {
    private:
        std::vector<LimitOrder> orders_;

    public:
        bool empty() const {
            return orders_.empty();
        }

        void addOrder(const LimitOrder &order) {
            orders_.push_back(order);
        }

        std::optional<Price> bestAsk() const {
            std::optional<Price> best_ask;

            for (LimitOrder order : orders_) {
                if (order.side == Side::Sell) {
                    if(!best_ask.has_value()) best_ask = order.price;
                    else if(order.price<best_ask.value()) best_ask = order.price;
                }
            }

            return best_ask;
        }
    };
}