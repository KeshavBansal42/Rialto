#pragma once

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/types.hpp"

namespace rialto {

inline void runEngineWorker(BoundedQueue<EngineCommand>& commands,
                            BoundedQueue<EngineReply>& replies) {
    Engine engine;
    while (const auto command = commands.waitPop()) {
        if (!replies.waitPush(processEngineCommand(engine, *command))) {
            commands.close();
            break;
        }
    }

    replies.close();
}

} // namespace rialto
