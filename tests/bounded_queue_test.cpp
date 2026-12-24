#include <iostream>

#include "rialto/bounded_queue.hpp"

int main() {
    rialto::BoundedQueue queue(2);
    if (!queue.tryPush(10) || !queue.tryPush(20)) {
        std::cerr << "Expected 10 and 20 to fit in the queue.\n";
        return 1;
    }
    if (queue.tryPush(30)) {
        std::cerr << "Expected pushing 30 to fail while the queue is full.\n";
        return 1;
    }
    if (queue.tryPop() != 10) {
        std::cerr << "Expected 10 to come out first.\n";
        return 1;
    }
    if (!queue.tryPush(30)) {
        std::cerr << "Expected 30 to fit after removing 10.\n";
        return 1;
    }
    if (queue.tryPop() != 20 || queue.tryPop() != 30) {
        std::cerr << "Expected 20 followed by 30.\n";
        return 1;
    }
    if (queue.tryPop()) {
        std::cerr << "Expected the next pop to report an empty queue.\n";
        return 1;
    }
    return 0;
}
