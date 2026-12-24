#pragma once

#include <cstddef>
#include <mutex>
#include <optional>
#include <queue>

namespace rialto {

class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity) : capacity_(capacity) {}

    bool tryPush(int value) {
        const std::lock_guard lock(mutex_);
        if (items_.size() == capacity_) {
            return false;
        }

        items_.push(value);
        return true;
    }

    std::optional<int> tryPop() {
        const std::lock_guard lock(mutex_);
        if (items_.empty()) {
            return std::nullopt;
        }

        const int oldest = items_.front();
        items_.pop();
        return oldest;
    }

private:
    std::size_t capacity_;
    std::mutex mutex_;
    std::queue<int> items_;
};

} // namespace rialto
