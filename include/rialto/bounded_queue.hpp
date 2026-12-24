#pragma once

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <queue>

namespace rialto {

class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity) : capacity_(capacity) {}

    bool tryPush(int value) {
        {
            const std::lock_guard lock(mutex_);
            if (items_.size() == capacity_) {
                return false;
            }

            items_.push(value);
        }

        not_empty_.notify_one();
        return true;
    }

    std::optional<int> tryPop() {
        const std::lock_guard lock(mutex_);
        if (items_.empty()) {
            return std::nullopt;
        }

        return popFront();
    }

    int waitPop() {
        std::unique_lock lock(mutex_);
        not_empty_.wait(lock, [this] { return !items_.empty(); });
        return popFront();
    }

private:
    // Call with mutex_ held and at least one item in the queue.
    int popFront() {
        const int oldest = items_.front();
        items_.pop();
        return oldest;
    }

    std::size_t capacity_;
    std::mutex mutex_;
    std::condition_variable not_empty_;
    std::queue<int> items_;
};

} // namespace rialto
