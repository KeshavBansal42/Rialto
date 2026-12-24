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
            if (closed_ || items_.size() == capacity_) {
                return false;
            }

            items_.push(value);
        }

        not_empty_.notify_one();
        return true;
    }

    bool waitPush(int value) {
        {
            std::unique_lock lock(mutex_);
            not_full_.wait(lock, [this] { return closed_ || items_.size() < capacity_; });
            if (closed_) {
                return false;
            }

            items_.push(value);
        }

        not_empty_.notify_one();
        return true;
    }

    std::optional<int> tryPop() {
        std::unique_lock lock(mutex_);
        if (items_.empty()) {
            return std::nullopt;
        }

        const int oldest = popFront();
        lock.unlock();
        not_full_.notify_one();
        return oldest;
    }

    std::optional<int> waitPop() {
        std::unique_lock lock(mutex_);
        not_empty_.wait(lock, [this] { return closed_ || !items_.empty(); });
        if (items_.empty()) {
            return std::nullopt;
        }

        const int oldest = popFront();
        lock.unlock();
        not_full_.notify_one();
        return oldest;
    }

    void close() {
        {
            const std::lock_guard lock(mutex_);
            closed_ = true;
        }

        not_empty_.notify_all();
        not_full_.notify_all();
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
    std::condition_variable not_full_;
    std::queue<int> items_;
    bool closed_ = false;
};

} // namespace rialto
