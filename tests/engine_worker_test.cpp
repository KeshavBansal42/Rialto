#include <cstdint>
#include <iostream>
#include <thread>
#include <variant>
#include <vector>

#include "rialto/engine_worker.hpp"

namespace {

bool testOrderReplies() {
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

    if (!buy_submitted || !buy_reply || buy_reply->client_id != key.client_id || buy_reply->order_id != key.order_id ||
        buy_reply->command_sequence != buy_sequence) {
        std::cerr << "Expected the buy reply to carry the submitted order key and sequence.\n";
        return false;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&buy_reply->result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the worker to rest all 10 units of the buy at 100.\n";
        return false;
    }
    if (buy_reply->best_bid != 100 || buy_reply->resting_order_count != 1) {
        std::cerr << "Expected best bid 100 and one resting order after the buy.\n";
        return false;
    }

    if (!cancel_submitted || !cancel_reply || cancel_reply->client_id != key.client_id ||
        cancel_reply->order_id != key.order_id ||
        cancel_reply->command_sequence != cancel_sequence) {
        std::cerr << "Expected the cancel reply to carry the same order key and the cancel sequence.\n";
        return false;
    }

    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&cancel_reply->result);
    if (!cancelled || cancelled->cancelled_quantity != 10) {
        std::cerr << "Expected the worker to cancel all 10 units.\n";
        return false;
    }
    if (cancel_reply->best_bid || cancel_reply->resting_order_count != 0) {
        std::cerr << "Expected no best bid and zero resting orders after the cancellation.\n";
        return false;
    }

    if (end) {
        std::cerr << "Expected std::nullopt after draining the worker's reply queue.\n";
        return false;
    }
    return true;
}

bool testSnapshotBetweenBuyAndCancel() {
    rialto::BoundedQueue<rialto::EngineCommand> commands(3);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr rialto::ClientId observer_id = 8;
    const rialto::EngineCommand submitted[] = {
        {key.client_id, 1, rialto::NewLimitFields{key.order_id, 0, 100, 10}},
        {observer_id, 2, rialto::SnapshotRequest{1}},
        {key.client_id, 3, rialto::CancelFields{key.order_id}},
    };
    for (const auto& command : submitted) {
        if (!commands.tryPush(command)) {
            std::cerr << "Expected the buy, snapshot request, and cancel to fit in the command queue.\n";
            return false;
        }
    }
    commands.close();

    std::thread worker([&commands, &replies] {
        rialto::runEngineWorker(commands, replies);
    });
    const auto buy_reply = replies.waitPop();
    const auto snapshot_reply = replies.waitPop();
    const auto cancel_reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (!buy_reply || buy_reply->command_sequence != 1 ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(buy_reply->result) ||
        !snapshot_reply || snapshot_reply->command_sequence != 2 || snapshot_reply->client_id != observer_id ||
        snapshot_reply->order_id || !cancel_reply || cancel_reply->command_sequence != 3 || end) {
        std::cerr << "Expected replies in buy, snapshot, and cancel order, then an empty reply queue.\n";
        return false;
    }

    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&cancel_reply->result);
    if (!cancelled || cancelled->cancelled_quantity != 10 || cancel_reply->resting_order_count != 0 ||
        cancel_reply->best_bid) {
        std::cerr << "Expected the cancel to remove all 10 units and empty the book.\n";
        return false;
    }

    const auto* snapshot = std::get_if<rialto::BookSnapshot>(&snapshot_reply->result);
    if (!snapshot || snapshot->bids != std::vector<rialto::BookLevel>{{100, 10}} || !snapshot->asks.empty()) {
        std::cerr << "Expected the earlier snapshot to still show the bid of 10 at 100 after cancellation.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool order_replies_passed = testOrderReplies();
    const bool snapshot_passed = testSnapshotBetweenBuyAndCancel();
    return order_replies_passed && snapshot_passed ? 0 : 1;
}
