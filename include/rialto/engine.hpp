#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

#include "rialto/book.hpp"
#include "rialto/types.hpp"

namespace rialto {

enum class OrderRejection : std::uint16_t {
    InvalidOrder = 1,
    StaleOrderId = 2,
    OrderNotFound = 3,
    CapacityReached = 4,
};

class PriceBounds {
public:
    constexpr PriceBounds() = default;

    constexpr PriceBounds(Price minimum, Price maximum) : minimum_(minimum), maximum_(maximum) {
        if (minimum <= 0 || maximum < minimum) {
            throw std::invalid_argument("Price bounds require 0 < minimum <= maximum.");
        }
    }

    constexpr bool contains(Price price) const noexcept { return minimum_ <= price && price <= maximum_; }

private:
    Price minimum_ = 1;
    Price maximum_ = std::numeric_limits<Price>::max();
};

struct LevelUpdate {
    Side side;
    Price price;
    std::uint64_t aggregate_quantity;

    bool operator==(const LevelUpdate&) const = default;
};

struct AcceptedLimitOrder {
    std::vector<Trade> trades;
    std::optional<LimitOrder> resting;
    std::optional<LevelUpdate> resting_level_update;
    std::vector<LevelUpdate> matched_level_updates;

    bool operator==(const AcceptedLimitOrder&) const = default;
};

using LimitOrderResult = std::variant<AcceptedLimitOrder, OrderRejection>;

struct AcceptedMarketOrder {
    std::vector<Trade> trades;
    Quantity unfilled;
    std::vector<LevelUpdate> level_updates;

    bool operator==(const AcceptedMarketOrder&) const = default;
};

using MarketOrderResult = std::variant<AcceptedMarketOrder, OrderRejection>;

struct AcceptedCancelOrder {
    Quantity cancelled_quantity;
    LevelUpdate level_update;

    bool operator==(const AcceptedCancelOrder&) const = default;
};

using CancelOrderResult = std::variant<AcceptedCancelOrder, OrderRejection>;

using EngineCommandResult = std::variant<AcceptedLimitOrder, AcceptedMarketOrder, AcceptedCancelOrder,
                                         OrderRejection, BookSnapshot>;

struct EngineReply {
    ClientId client_id;
    std::optional<OrderId> order_id;
    std::uint64_t command_sequence;
    EngineCommandResult result;
    std::optional<Price> best_bid;
    std::size_t resting_order_count;

    bool operator==(const EngineReply&) const = default;
};

inline std::vector<LevelUpdate> collectMatchedLevelUpdates(const OrderBook& book, Side incoming_side,
                                                          const std::vector<Trade>& trades) {
    const auto resting_side = incoming_side == Side::Buy ? Side::Sell : Side::Buy;
    std::vector<LevelUpdate> level_updates;
    for (const auto& trade : trades) {
        // Matching exhausts each level before advancing, so trades at the same price are consecutive.
        if (!level_updates.empty() && level_updates.back().price == trade.price) {
            continue;
        }
        level_updates.push_back({resting_side, trade.price, book.levelQuantityAt(resting_side, trade.price)});
    }
    return level_updates;
}

inline LimitOrderResult processLimitOrder(OrderBook& book, ClientId client_id,
                                          const NewLimitFields& fields,
                                          std::optional<std::size_t> resting_order_limit = std::nullopt,
                                          PriceBounds price_bounds = {}) {
    if (fields.wire_side > 1 || !std::in_range<Price>(fields.price_ticks) || fields.quantity == 0) {
        return OrderRejection::InvalidOrder;
    }
    const auto price = static_cast<Price>(fields.price_ticks);
    if (!price_bounds.contains(price)) {
        return OrderRejection::InvalidOrder;
    }

    const OrderKey key{client_id, fields.order_id};
    if (resting_order_limit && book.restingOrderCount() >= *resting_order_limit) {
        return book.orderIdAvailable(key) ? OrderRejection::CapacityReached : OrderRejection::StaleOrderId;
    }

    LimitOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? Side::Buy : Side::Sell,
        .price = price,
        .quantity = fields.quantity,
    };
    auto trades = book.matchLimitOrder(order);
    if (!trades) {
        return OrderRejection::StaleOrderId;
    }

    const auto resting = book.restingOrder(order.key);
    std::optional<LevelUpdate> resting_level_update;
    if (resting) {
        resting_level_update = LevelUpdate{
            .side = resting->side,
            .price = resting->price,
            .aggregate_quantity = book.levelQuantityAt(resting->side, resting->price),
        };
    }
    auto matched_level_updates = collectMatchedLevelUpdates(book, order.side, *trades);
    return AcceptedLimitOrder{std::move(*trades), resting, resting_level_update, std::move(matched_level_updates)};
}

inline MarketOrderResult processMarketOrder(OrderBook& book, ClientId client_id,
                                            const NewMarketFields& fields) {
    if (fields.wire_side > 1 || fields.quantity == 0) {
        return OrderRejection::InvalidOrder;
    }

    MarketOrder order{
        .key = {client_id, fields.order_id},
        .side = fields.wire_side == 0 ? Side::Buy : Side::Sell,
        .quantity = fields.quantity,
    };
    auto trades = book.matchMarketOrder(order);
    if (!trades) {
        return OrderRejection::StaleOrderId;
    }

    auto level_updates = collectMatchedLevelUpdates(book, order.side, *trades);
    return AcceptedMarketOrder{std::move(*trades), order.quantity, std::move(level_updates)};
}

inline CancelOrderResult processCancelOrder(OrderBook& book, const OrderKey& key) {
    const auto resting = book.restingOrder(key);
    if (!resting || !book.cancelOrder(key)) {
        return OrderRejection::OrderNotFound;
    }

    return AcceptedCancelOrder{
        .cancelled_quantity = resting->quantity,
        .level_update = {
            .side = resting->side,
            .price = resting->price,
            .aggregate_quantity = book.levelQuantityAt(resting->side, resting->price),
        },
    };
}

class Engine {
public:
    Engine() = default;

    explicit Engine(PriceBounds price_bounds) : Engine(std::nullopt, price_bounds) {}

    explicit Engine(std::optional<std::size_t> resting_order_limit, PriceBounds price_bounds = {})
        : resting_order_limit_(resting_order_limit), price_bounds_(price_bounds) {}

    EngineCommandResult processCommand(const EngineCommand& command) {
        const auto to_command_result = [](auto&& result) -> EngineCommandResult {
            return std::forward<decltype(result)>(result);
        };

        if (const auto* limit = std::get_if<NewLimitFields>(&command.payload)) {
            return std::visit(to_command_result, processLimitOrder(command.client_id, *limit));
        }
        if (const auto* market = std::get_if<NewMarketFields>(&command.payload)) {
            return std::visit(to_command_result, processMarketOrder(command.client_id, *market));
        }
        if (const auto* request = std::get_if<SnapshotRequest>(&command.payload)) {
            return snapshot(request->depth);
        }

        const auto& cancel = std::get<CancelFields>(command.payload);
        return std::visit(to_command_result, processCancelOrder({command.client_id, cancel.order_id}));
    }

    LimitOrderResult processLimitOrder(ClientId client_id, const NewLimitFields& fields) {
        return rialto::processLimitOrder(book_, client_id, fields, resting_order_limit_, price_bounds_);
    }

    MarketOrderResult processMarketOrder(ClientId client_id, const NewMarketFields& fields) {
        return rialto::processMarketOrder(book_, client_id, fields);
    }

    CancelOrderResult processCancelOrder(const OrderKey& key) {
        return rialto::processCancelOrder(book_, key);
    }

    std::optional<Price> bestBid() const {
        return book_.bestBid();
    }

    bool empty() const {
        return book_.empty();
    }

    std::size_t restingOrderCount() const {
        return book_.restingOrderCount();
    }

    BookSnapshot snapshot(std::size_t depth) const {
        return book_.snapshot(depth);
    }

private:
    OrderBook book_;
    std::optional<std::size_t> resting_order_limit_;
    PriceBounds price_bounds_;
};

inline EngineReply processEngineCommand(Engine& engine, const EngineCommand& command) {
    const auto order_id = std::visit([](const auto& fields) -> std::optional<OrderId> {
        if constexpr (requires { fields.order_id; }) {
            return fields.order_id;
        } else {
            return std::nullopt;
        }
    }, command.payload);
    auto result = engine.processCommand(command);
    return {
        .client_id = command.client_id,
        .order_id = order_id,
        .command_sequence = command.command_sequence,
        .result = std::move(result),
        .best_bid = engine.bestBid(),
        .resting_order_count = engine.restingOrderCount(),
    };
}

} // namespace rialto
