#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <limits>
#include <stdexcept>
#include <variant>

namespace rialto
{
    using Price = std::int64_t;

    class PriceBounds {
    public:
        constexpr PriceBounds() = default;

        constexpr PriceBounds(Price minimum, Price maximum) : minimum_(minimum), maximum_(maximum) {
            if (!valid(minimum, maximum)) {
                throw std::invalid_argument("Price bounds require 0 < minimum <= maximum.");
            }
        }

        static constexpr bool valid(Price minimum, Price maximum) noexcept {
            return minimum > 0 && minimum <= maximum;
        }

        constexpr Price minimum() const noexcept { return minimum_; }
        constexpr Price maximum() const noexcept { return maximum_; }
        constexpr bool contains(Price price) const noexcept { return minimum_ <= price && price <= maximum_; }
        constexpr bool operator==(const PriceBounds&) const = default;

    private:
        Price minimum_ = 1;
        Price maximum_ = std::numeric_limits<Price>::max();
    };

    using Quantity = std::uint32_t;

    using OrderId = std::uint64_t;

    using ClientId = std::uint64_t;
    
    enum class Side { Buy , Sell };

    struct OrderKey {
        ClientId client_id;
        OrderId order_id;

        bool operator==(const OrderKey&) const = default;
    };

    struct OrderKeyHash {
        std::size_t operator()(const OrderKey& key) const {
            std::size_t client_hash = std::hash<ClientId>{}(key.client_id);
            std::size_t order_hash = std::hash<OrderId>{}(key.order_id);

            std::size_t hash = client_hash * 31 + order_hash;
            return hash;
        }
    };
    
    struct LimitOrder {
        OrderKey key;
        Side side;
        Price price;
        Quantity quantity;

        bool operator==(const LimitOrder&) const = default;
    };

    struct NewLimitFields {
        OrderId order_id;
        std::uint8_t wire_side;
        std::uint64_t price_ticks;
        Quantity quantity;
    };

    struct MarketOrder {
        OrderKey key;
        Side side;
        Quantity quantity;
    };

    struct NewMarketFields {
        OrderId order_id;
        std::uint8_t wire_side;
        Quantity quantity;
    };

    struct CancelFields {
        OrderId order_id;
    };

    struct SnapshotRequest {
        std::size_t depth;
    };

    using CommandPayload = std::variant<NewLimitFields, NewMarketFields, CancelFields, SnapshotRequest>;

    struct EngineCommand {
        ClientId client_id;
        std::uint64_t command_sequence;
        CommandPayload payload;
    };

    struct Trade {
        OrderKey buy_key;
        OrderKey sell_key;
        Quantity quantity;
        Price price;
        Quantity buy_remaining;
        Quantity sell_remaining;

        bool operator==(const Trade&) const = default;
    };
} // namespace rialto
