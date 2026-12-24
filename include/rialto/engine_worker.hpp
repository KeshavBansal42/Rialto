#pragma once

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/types.hpp"

namespace rialto {

template <typename NotifyReply>
void runEngineWorker(BoundedQueue<EngineCommand>& commands, BoundedQueue<EngineReply>& replies,
                     NotifyReply notify_reply) {
    Engine engine;
    while (const auto command = commands.waitPop()) {
        if (!replies.waitPush(processEngineCommand(engine, *command)) || !notify_reply()) {
            commands.close();
            break;
        }
    }

    replies.close();
}

inline void runEngineWorker(BoundedQueue<EngineCommand>& commands,
                            BoundedQueue<EngineReply>& replies) {
    runEngineWorker(commands, replies, [] { return true; });
}

} // namespace rialto
