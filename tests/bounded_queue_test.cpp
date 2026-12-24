#include <iostream>
#include <thread>
#include <vector>

#include "rialto/bounded_queue.hpp"

namespace {

bool testFullAndEmptyQueue() {
    rialto::BoundedQueue queue(2);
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
    rialto::BoundedQueue queue(2);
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
    rialto::BoundedQueue queue(2);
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

} // namespace

int main() {
    const bool single_thread_passed = testFullAndEmptyQueue();
    const bool closed_queue_passed = testClosedQueueDrainsPendingItems();
    const bool two_threads_passed = testProducerAndConsumer();
    return single_thread_passed && closed_queue_passed && two_threads_passed ? 0 : 1;
}
