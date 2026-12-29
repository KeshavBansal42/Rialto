#include <iostream>
#include <latch>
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

bool testWaitPopWakesAndDrainsOnClose() {
    rialto::SpscQueue<rialto::EngineCommand> queue{2};
    std::latch ready{1};
    std::latch first_popped{1};
    std::latch closed{1};
    std::optional<rialto::EngineCommand> first;
    std::optional<rialto::EngineCommand> second;
    std::optional<rialto::EngineCommand> end;

    std::thread consumer([&] {
        ready.count_down();
        first = queue.waitPop();
        first_popped.count_down();
        closed.wait();
        second = queue.waitPop();
        end = queue.waitPop();
    });

    ready.wait();
    const bool pushed_buy = queue.tryPush({3, 7, rialto::NewLimitFields{42, 0, 100, 10}});
    if (pushed_buy) {
        // The first push must let the consumer proceed before close can wake it.
        first_popped.wait();
    }
    const bool pushed_cancel = queue.tryPush({3, 8, rialto::CancelFields{42}});
    queue.close();
    closed.count_down();
    consumer.join();

    if (!pushed_buy || !pushed_cancel || !first || !second || end ||
        first->command_sequence != 7 || !std::holds_alternative<rialto::NewLimitFields>(first->payload) ||
        second->command_sequence != 8 || !std::holds_alternative<rialto::CancelFields>(second->payload)) {
        std::cerr << "Expected the buy to wake the consumer and the pending cancel to drain before nullopt.\n";
        return false;
    }
    return true;
}

bool testClosingEmptyQueueWakesConsumer() {
    rialto::SpscQueue<int> queue{2};
    std::latch ready{1};
    std::optional<int> result = 0;
    std::thread consumer([&] {
        ready.count_down();
        result = queue.waitPop();
    });

    ready.wait();
    queue.close();
    consumer.join();

    if (result || queue.tryPush(10)) {
        std::cerr << "Expected an empty result and no new pushes after closing the empty queue.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool passed = testWraparound() && testProducerAndConsumer() && testEngineCommandRoundTrip() &&
                        testWaitPopWakesAndDrainsOnClose() && testClosingEmptyQueueWakesConsumer();
    return passed ? 0 : 1;
}
