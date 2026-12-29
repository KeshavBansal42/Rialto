#pragma once

#include <concepts>
#include <cstddef>
#include <new>
#include <optional>
#include <utility>

#include "rialto/bounded_queue.hpp"
#include "rialto/engine.hpp"
#include "rialto/journal/writer.hpp"
#include "rialto/types.hpp"

namespace rialto {

enum class EngineWorkerStatus {
    Completed,
    CappedBookAllocationFailed,
    ReplyQueueClosed,
    ReplyNotificationFailed,
    JournalAppendFailed,
    JournalCloseFailed,
};

template <typename NotifyReply, typename CommandQueue>
    requires std::invocable<NotifyReply&>
EngineWorkerStatus runEngineWorker(CommandQueue& commands, BoundedQueue<EngineReply>& replies,
                                   NotifyReply notify_reply,
                                   std::optional<journal::JournalWriter> journal_writer = std::nullopt,
                                   std::optional<std::size_t> resting_order_limit = std::nullopt,
                                   PriceBounds price_bounds = {}) {
    // A journaled run uses the settings stored in its header.
    std::optional<Engine> engine;
    try {
        engine.emplace(journal_writer ? journal_writer->restingOrderLimit() : resting_order_limit,
                       journal_writer ? journal_writer->priceBounds() : price_bounds);
    } catch (const std::bad_alloc&) {
        commands.close();
        replies.close();
        return EngineWorkerStatus::CappedBookAllocationFailed;
    }
    auto status = EngineWorkerStatus::Completed;
    while (const auto command = commands.waitPop()) {
        if (journal_writer && !journal_writer->append(*command)) {
            status = EngineWorkerStatus::JournalAppendFailed;
            break;
        }

        const auto pushed = replies.waitPushWithResult(processEngineCommand(*engine, *command));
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

template <typename CommandQueue>
EngineWorkerStatus runEngineWorker(CommandQueue& commands, BoundedQueue<EngineReply>& replies,
                                   std::optional<journal::JournalWriter> journal_writer = std::nullopt) {
    return runEngineWorker(commands, replies, [] { return true; }, std::move(journal_writer));
}

} // namespace rialto
