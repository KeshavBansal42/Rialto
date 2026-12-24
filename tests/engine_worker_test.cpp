#include <cstdint>
#include <iostream>
#include <thread>
#include <variant>

#include "rialto/engine_worker.hpp"

int main() {
    rialto::BoundedQueue<rialto::EngineCommand> commands(1);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr std::uint64_t command_sequence = 42;

    std::thread worker([&commands, &replies] {
        rialto::runEngineWorker(commands, replies);
    });
    const bool submitted = commands.waitPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = command_sequence,
        .payload = rialto::NewLimitFields{key.order_id, 0, 100, 10},
    });
    commands.close();

    const auto reply = replies.waitPop();
    const auto end = replies.waitPop();
    worker.join();

    if (!submitted || !reply || reply->client_id != key.client_id ||
        reply->command_sequence != command_sequence) {
        std::cerr << "Expected a reply with the submitted client ID and command sequence.\n";
        return 1;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&reply->result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the worker to rest all 10 units of the buy at 100.\n";
        return 1;
    }
    if (end) {
        std::cerr << "Expected std::nullopt after draining the worker's reply queue.\n";
        return 1;
    }
    return 0;
}
