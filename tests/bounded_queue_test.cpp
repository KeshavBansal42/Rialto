#include <iostream>
#include <memory>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "rialto/bounded_queue.hpp"
#include "rialto/types.hpp"

namespace {

bool testFullAndEmptyQueue() {
    rialto::BoundedQueue<int> queue(2);
    if (!queue.tryPush(10) || !queue.tryPush(20)) {
        std::cerr << "Expected 10 and 20 to fit in the queue.\n";
        return false;
    }
    if (queue.tryPush(30)) {
        std::cerr << "Expected pushing 30 to fail while the queue is full.\n";
        return false;
    }
    if (queue.tryPop() != 10) {
        std::cerr << "Expected 10 to come out first.\n";
        return false;
    }
    if (!queue.tryPush(30)) {
        std::cerr << "Expected 30 to fit after removing 10.\n";
        return false;
    }
    if (queue.tryPop() != 20 || queue.tryPop() != 30) {
        std::cerr << "Expected 20 followed by 30.\n";
        return false;
    }
    if (queue.tryPop()) {
        std::cerr << "Expected the next pop to report an empty queue.\n";
        return false;
    }
    return true;
}

bool testClosedQueueDrainsPendingItems() {
    rialto::BoundedQueue<int> queue(2);
    if (!queue.waitPush(10) || !queue.waitPush(20)) {
        std::cerr << "Expected both items to fit before closing the queue.\n";
        return false;
    }

    queue.close();
    if (queue.waitPop() != 10) {
        std::cerr << "Expected 10 to come out first after closing the queue.\n";
        return false;
    }
    if (queue.tryPush(30) || queue.waitPush(30)) {
        std::cerr << "Expected a closed queue to reject new items even with a free slot.\n";
        return false;
    }
    if (queue.waitPop() != 20 || queue.waitPop()) {
        std::cerr << "Expected 20 followed by std::nullopt after closing the queue.\n";
        return false;
    }
    return true;
}

bool testProducerAndConsumer() {
    constexpr int item_count = 1000;
    rialto::BoundedQueue<int> queue(2);
    std::vector<int> received;
    received.reserve(item_count);

    std::thread producer([&queue] {
        for (int value = 1; value <= item_count; ++value) {
            if (!queue.waitPush(value)) {
                break;
            }
        }
        queue.close();
    });
    std::thread consumer([&queue, &received] {
        while (const auto item = queue.waitPop()) {
            received.push_back(*item);
        }
    });

    producer.join();
    consumer.join();

    if (received.size() != item_count) {
        std::cerr << "Expected " << item_count << " items before std::nullopt, got "
                  << received.size() << ".\n";
        return false;
    }
    int expected = 1;
    for (const int value : received) {
        if (value != expected) {
            std::cerr << "Expected " << expected << " from the queue, got " << value << ".\n";
            return false;
        }
        ++expected;
    }
    if (queue.tryPop()) {
        std::cerr << "Expected an empty queue after transferring all values.\n";
        return false;
    }
    return true;
}

bool testFailedPushKeepsUniquePointer() {
    rialto::BoundedQueue<std::unique_ptr<int>> queue(1);
    auto first = std::make_unique<int>(10);
    auto second = std::make_unique<int>(20);
    const auto* second_address = second.get();

    if (!queue.tryPush(std::move(first)) || first) {
        std::cerr << "Expected the first push to transfer ownership to the queue.\n";
        return false;
    }
    if (queue.tryPush(std::move(second)) || second.get() != second_address) {
        std::cerr << "Expected a failed push to leave the second pointer with its caller.\n";
        return false;
    }

    const auto first_item = queue.tryPop();
    if (!first_item || !*first_item || **first_item != 10) {
        std::cerr << "Expected to pop the first value, 10.\n";
        return false;
    }
    if (!queue.tryPush(std::move(second)) || second) {
        std::cerr << "Expected the retry to transfer ownership of the second pointer.\n";
        return false;
    }

    const auto second_item = queue.tryPop();
    if (!second_item || second_item->get() != second_address || **second_item != 20) {
        std::cerr << "Expected the original second pointer with value 20.\n";
        return false;
    }
    return true;
}

bool testEngineCommandSurvivesQueue() {
    rialto::BoundedQueue<rialto::EngineCommand> queue(1);
    const rialto::EngineCommand submitted{
        .client_id = 3,
        .command_sequence = 7,
        .payload = rialto::NewLimitFields{
            .order_id = 42,
            .wire_side = 0,
            .price_ticks = 100,
            .quantity = 10,
        },
    };

    if (!queue.tryPush(submitted)) {
        std::cerr << "Expected the limit buy command to fit in an empty queue.\n";
        return false;
    }

    const auto received = queue.tryPop();
    if (!received || received->client_id != 3 || received->command_sequence != 7) {
        std::cerr << "Expected to pop a command with client ID 3 and command sequence 7.\n";
        return false;
    }

    const auto* order = std::get_if<rialto::NewLimitFields>(&received->payload);
    if (!order || order->order_id != 42 || order->wire_side != 0 ||
        order->price_ticks != 100 || order->quantity != 10) {
        std::cerr << "Expected order 42 to still be a limit buy of 10 units at 100.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool single_thread_passed = testFullAndEmptyQueue();
    const bool closed_queue_passed = testClosedQueueDrainsPendingItems();
    const bool two_threads_passed = testProducerAndConsumer();
    const bool ownership_passed = testFailedPushKeepsUniquePointer();
    const bool command_passed = testEngineCommandSurvivesQueue();
    const bool passed = single_thread_passed && closed_queue_passed && two_threads_passed &&
                        ownership_passed && command_passed;
    return passed ? 0 : 1;
}
