#include <iostream>
#include <optional>
#include <thread>

#include "rialto/spsc_queue.hpp"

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

} // namespace

int main() {
    return testWraparound() && testProducerAndConsumer() ? 0 : 1;
}
