#pragma once

#include <cstdint>

namespace rialto
{
    using Price = std::int64_t;

    using Quantity = std::uint32_t;

    using OrderId = std::uint64_t;

    using ClientId = std::uint64_t;
    
    enum class Side { Buy , Sell };

    struct OrderKey {
        ClientId client_id;
        OrderId order_id;

        bool operator==(const OrderKey&) const = default;
    };
    
    struct LimitOrder {
        OrderKey key;
        Side side;
        Price price;
        Quantity quantity;
    };
} // namespace rialto
