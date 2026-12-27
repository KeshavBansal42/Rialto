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
        const auto pushed = replies.waitPushWithResult(processEngineCommand(engine, *command));
        if (pushed == QueuePushResult::Closed || (pushed == QueuePushResult::PushedToEmpty && !notify_reply())) {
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
