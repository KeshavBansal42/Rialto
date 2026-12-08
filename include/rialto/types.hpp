#pragma once

#include <cstdint>

namespace rialto
{
    using Price = std::int64_t;

    using Quantity = std::uint32_t;

    using OrderId = std::uint64_t;

    enum class Side { Buy , Sell };

    struct LimitOrder {
        OrderId id;
        Side side;
        Price price;
        Quantity quantity;
    };
} // namespace rialto
