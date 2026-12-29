#include <iostream>

#include "rialto/spsc_queue.hpp"

int main() {
    rialto::SpscQueue<int> queue{2};
    if (!queue.tryPush(10) || !queue.tryPush(20) || queue.tryPush(30)) {
        std::cerr << "Expected room for 10 and 20, with 30 refused while the queue is full.\n";
        return 1;
    }
    if (queue.tryPop() != 10 || !queue.tryPush(30)) {
        std::cerr << "Expected popping 10 to make room for 30.\n";
        return 1;
    }
    if (queue.tryPop() != 20 || queue.tryPop() != 30 || queue.tryPop()) {
        std::cerr << "Expected 20 and 30 in order, followed by an empty queue.\n";
        return 1;
    }
    return 0;
}
