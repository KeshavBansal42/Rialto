#include <cstdint>
#include <iostream>
#include <thread>
#include <variant>

#include "rialto/engine_worker.hpp"

int main() {
    rialto::BoundedQueue<rialto::EngineCommand> commands(1);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr std::uint64_t buy_sequence = 42;
    constexpr std::uint64_t cancel_sequence = 43;

    std::thread worker([&commands, &replies] {
        rialto::runEngineWorker(commands, replies);
    });
    const bool buy_submitted = commands.waitPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = buy_sequence,
        .payload = rialto::NewLimitFields{key.order_id, 0, 100, 10},
    });
    const auto buy_reply = replies.waitPop();

    const bool cancel_submitted = commands.waitPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = cancel_sequence,
        .payload = rialto::CancelFields{key.order_id},
    });
    commands.close();

    const auto cancel_reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (!buy_submitted || !buy_reply || buy_reply->key != key ||
        buy_reply->command_sequence != buy_sequence) {
        std::cerr << "Expected the buy reply to carry the submitted order key and sequence.\n";
        return 1;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&buy_reply->result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the worker to rest all 10 units of the buy at 100.\n";
        return 1;
    }
    if (buy_reply->best_bid != 100 || buy_reply->resting_order_count != 1) {
        std::cerr << "Expected best bid 100 and one resting order after the buy.\n";
        return 1;
    }

    if (!cancel_submitted || !cancel_reply || cancel_reply->key != key ||
        cancel_reply->command_sequence != cancel_sequence) {
        std::cerr << "Expected the cancel reply to carry the same order key and the cancel sequence.\n";
        return 1;
    }

    const auto* cancelled_quantity = std::get_if<rialto::Quantity>(&cancel_reply->result);
    if (!cancelled_quantity || *cancelled_quantity != 10) {
        std::cerr << "Expected the worker to cancel all 10 units.\n";
        return 1;
    }
    if (cancel_reply->best_bid || cancel_reply->resting_order_count != 0) {
        std::cerr << "Expected no best bid and zero resting orders after the cancellation.\n";
        return 1;
    }

    if (end) {
        std::cerr << "Expected std::nullopt after draining the worker's reply queue.\n";
        return 1;
    }
    return 0;
}
