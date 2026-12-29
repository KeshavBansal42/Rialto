#include <iostream>
#include <optional>
#include <thread>
#include <variant>

#include "rialto/spsc_queue.hpp"
#include "rialto/types.hpp"

namespace {

bool testWraparound() {
    rialto::SpscQueue<int> queue{2};
    if (!queue.tryPush(10) || !queue.tryPush(20) || queue.tryPush(30)) {
        std::cerr << "Expected room for 10 and 20, with 30 refused while the queue is full.\n";
        return false;
    }
    if (queue.tryPop() != 10 || !queue.tryPush(30)) {
        std::cerr << "Expected popping 10 to make room for 30.\n";
        return false;
    }
    if (queue.tryPop() != 20 || queue.tryPop() != 30 || queue.tryPop()) {
        std::cerr << "Expected 20 and 30 in order, followed by an empty queue.\n";
        return false;
    }
    return true;
}

bool testProducerAndConsumer() {
    constexpr int item_count = 100'000;
    rialto::SpscQueue<int> queue{2};
    bool in_order = true;

    std::thread producer([&queue] {
        for (int value = 1; value <= item_count; ++value) {
            while (!queue.tryPush(value)) {
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&queue, &in_order] {
        for (int expected = 1; expected <= item_count; ++expected) {
            std::optional<int> value;
            while (!(value = queue.tryPop())) {
                std::this_thread::yield();
            }
            // Keep draining after a mismatch so the producer can finish.
            if (*value != expected && in_order) {
                std::cerr << "Expected " << expected << " from the SPSC queue, got " << *value << ".\n";
                in_order = false;
            }
        }
    });

    producer.join();
    consumer.join();
    if (queue.tryPop()) {
        std::cerr << "Expected the SPSC queue to be empty after the transfer.\n";
        return false;
    }
    return in_order;
}

bool testEngineCommandRoundTrip() {
    rialto::SpscQueue<rialto::EngineCommand> queue{2};
    constexpr rialto::NewLimitFields buy_fields{42, 0, 100, 10};
    constexpr rialto::EngineCommand buy{3, 7, buy_fields};
    constexpr rialto::EngineCommand cancel{3, 8, rialto::CancelFields{buy_fields.order_id}};
    if (!queue.tryPush(buy) || !queue.tryPush(cancel)) {
        std::cerr << "Expected both engine commands to fit in the queue.\n";
        return false;
    }

    const auto first = queue.tryPop();
    const auto* received_buy = first ? std::get_if<rialto::NewLimitFields>(&first->payload) : nullptr;
    if (!received_buy || first->client_id != buy.client_id || first->command_sequence != buy.command_sequence ||
        received_buy->order_id != buy_fields.order_id || received_buy->wire_side != buy_fields.wire_side ||
        received_buy->price_ticks != buy_fields.price_ticks || received_buy->quantity != buy_fields.quantity) {
        std::cerr << "Expected client 3's limit buy of 10 at 100 for order 42 and sequence 7 first.\n";
        return false;
    }

    const auto second = queue.tryPop();
    const auto* received_cancel = second ? std::get_if<rialto::CancelFields>(&second->payload) : nullptr;
    if (!received_cancel || second->client_id != cancel.client_id ||
        second->command_sequence != cancel.command_sequence || received_cancel->order_id != buy_fields.order_id) {
        std::cerr << "Expected client 3's cancel for order 42 and sequence 8 second.\n";
        return false;
    }

    if (queue.tryPop()) {
        std::cerr << "Expected the queue to be empty after both engine commands.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    return testWraparound() && testProducerAndConsumer() && testEngineCommandRoundTrip() ? 0 : 1;
}
