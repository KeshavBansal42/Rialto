#include <array>
#include <iostream>
#include <thread>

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

bool testProducerAndConsumer() {
    constexpr int item_count = 1000;
    rialto::BoundedQueue queue(2);
    std::array<int, item_count> received{};

    std::thread producer([&queue] {
        for (int value = 1; value <= item_count; ++value) {
            while (!queue.tryPush(value)) {
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&queue, &received] {
        for (int& value : received) {
            auto item = queue.tryPop();
            while (!item) {
                std::this_thread::yield();
                item = queue.tryPop();
            }
            value = *item;
        }
    });

    producer.join();
    consumer.join();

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
    const bool two_threads_passed = testProducerAndConsumer();
    return single_thread_passed && two_threads_passed ? 0 : 1;
}
