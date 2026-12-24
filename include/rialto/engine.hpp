#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "rialto/book.hpp"
#include "rialto/types.hpp"

namespace rialto {

enum class OrderRejection : std::uint16_t {
    InvalidOrder = 1,
    StaleOrderId = 2,
};

struct AcceptedLimitOrder {
    std::vector<Trade> trades;
    std::optional<LimitOrder> resting;
};

using LimitOrderResult = std::variant<AcceptedLimitOrder, OrderRejection>;

inline LimitOrderResult processLimitOrder(OrderBook& book, ClientId client_id,
                                          const NewLimitFields& fields) {
    if (fields.wire_side > 1 || fields.price_ticks == 0 ||
        !std::in_range<Price>(fields.price_ticks) || fields.quantity == 0) {
        return OrderRejection::InvalidOrder;
    }

    LimitOrder order{
        .key = {client_id, fields.order_id},
        .side = fields.wire_side == 0 ? Side::Buy : Side::Sell,
        .price = static_cast<Price>(fields.price_ticks),
        .quantity = fields.quantity,
    };
    auto trades = book.matchLimitOrder(order);
    if (!trades) {
        return OrderRejection::StaleOrderId;
    }

    return AcceptedLimitOrder{std::move(*trades), book.restingOrder(order.key)};
}

} // namespace rialto
