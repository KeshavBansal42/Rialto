#pragma once

#include <cstdint>
#include <utility>

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/types.hpp"

namespace rialto {

struct EngineReply {
    ClientId client_id;
    std::uint64_t command_sequence;
    EngineCommandResult result;
};

inline void runEngineWorker(BoundedQueue<EngineCommand>& commands,
                            BoundedQueue<EngineReply>& replies) {
    Engine engine;
    while (const auto command = commands.waitPop()) {
        EngineReply reply{
            .client_id = command->client_id,
            .command_sequence = command->command_sequence,
            .result = engine.processCommand(*command),
        };
        if (!replies.waitPush(std::move(reply))) {
            commands.close();
            break;
        }
    }

    replies.close();
}

} // namespace rialto
