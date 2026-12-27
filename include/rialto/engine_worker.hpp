#pragma once

#include <concepts>
#include <optional>
#include <utility>

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/journal/writer.hpp"
#include "rialto/types.hpp"

namespace rialto {

enum class EngineWorkerStatus {
    Completed,
    ReplyQueueClosed,
    ReplyNotificationFailed,
    JournalAppendFailed,
    JournalCloseFailed,
};

template <typename NotifyReply>
    requires std::invocable<NotifyReply&>
EngineWorkerStatus runEngineWorker(BoundedQueue<EngineCommand>& commands, BoundedQueue<EngineReply>& replies,
                                   NotifyReply notify_reply,
                                   std::optional<journal::JournalWriter> journal_writer = std::nullopt) {
    Engine engine;
    auto status = EngineWorkerStatus::Completed;
    while (const auto command = commands.waitPop()) {
        if (journal_writer && !journal_writer->append(*command)) {
            status = EngineWorkerStatus::JournalAppendFailed;
            break;
        }

        const auto pushed = replies.waitPushWithResult(processEngineCommand(engine, *command));
        if (pushed == QueuePushResult::Closed || (pushed == QueuePushResult::PushedToEmpty && !notify_reply())) {
            status = pushed == QueuePushResult::Closed ? EngineWorkerStatus::ReplyQueueClosed
                                                       : EngineWorkerStatus::ReplyNotificationFailed;
            break;
        }
    }

    if (status != EngineWorkerStatus::Completed) {
        commands.close();
    }
    if (journal_writer && !journal_writer->close() && status != EngineWorkerStatus::JournalAppendFailed) {
        status = EngineWorkerStatus::JournalCloseFailed;
    }
    replies.close();
    return status;
}

inline EngineWorkerStatus runEngineWorker(BoundedQueue<EngineCommand>& commands, BoundedQueue<EngineReply>& replies,
                                          std::optional<journal::JournalWriter> journal_writer = std::nullopt) {
    return runEngineWorker(commands, replies, [] { return true; }, std::move(journal_writer));
}

} // namespace rialto
