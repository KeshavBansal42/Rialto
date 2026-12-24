#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/types.hpp"

namespace rialto {

struct EngineReply {
    OrderKey key;
    std::uint64_t command_sequence;
    EngineCommandResult result;
    std::optional<Price> best_bid;
    std::size_t resting_order_count;
};

inline void runEngineWorker(BoundedQueue<EngineCommand>& commands,
                            BoundedQueue<EngineReply>& replies) {
    Engine engine;
    while (const auto command = commands.waitPop()) {
        const auto order_id = std::visit([](const auto& fields) { return fields.order_id; }, command->payload);
        auto result = engine.processCommand(*command);
        EngineReply reply{
            .key = {command->client_id, order_id},
            .command_sequence = command->command_sequence,
            .result = std::move(result),
            .best_bid = engine.bestBid(),
            .resting_order_count = engine.restingOrderCount(),
        };
        if (!replies.waitPush(std::move(reply))) {
            commands.close();
            break;
        }
    }

    replies.close();
}

} // namespace rialto
