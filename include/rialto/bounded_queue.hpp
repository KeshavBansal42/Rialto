#pragma once

#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <queue>
#include <utility>

namespace rialto {

enum class QueuePushResult { Closed, PushedToEmpty, PushedToNonempty };

template <typename T>
class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity) : capacity_(capacity) {}

    template <typename U>
        requires std::constructible_from<T, U&&>
    bool tryPush(U&& value) {
        {
            const std::lock_guard lock(mutex_);
            if (closed_ || items_.size() == capacity_) {
                return false;
            }

            items_.emplace(std::forward<U>(value));
        }

        not_empty_.notify_one();
        return true;
    }

    template <typename U>
        requires std::constructible_from<T, U&&>
    bool waitPush(U&& value) {
        return waitPushWithResult(std::forward<U>(value)) != QueuePushResult::Closed;
    }

    template <typename U>
        requires std::constructible_from<T, U&&>
    QueuePushResult waitPushWithResult(U&& value) {
        QueuePushResult result;
        {
            std::unique_lock lock(mutex_);
            not_full_.wait(lock, [this] { return closed_ || items_.size() < capacity_; });
            if (closed_) {
                return QueuePushResult::Closed;
            }

            result = items_.empty() ? QueuePushResult::PushedToEmpty : QueuePushResult::PushedToNonempty;
            items_.emplace(std::forward<U>(value));
        }

        not_empty_.notify_one();
        return result;
    }

    std::optional<T> tryPop() {
        std::unique_lock lock(mutex_);
        if (items_.empty()) {
            return std::nullopt;
        }

        auto oldest = popFront();
        lock.unlock();
        not_full_.notify_one();
        return oldest;
    }

    std::optional<T> waitPop() {
        std::unique_lock lock(mutex_);
        not_empty_.wait(lock, [this] { return closed_ || !items_.empty(); });
        if (items_.empty()) {
            return std::nullopt;
        }

        auto oldest = popFront();
        lock.unlock();
        not_full_.notify_one();
        return oldest;
    }

    std::size_t size() const {
        const std::lock_guard lock(mutex_);
        return items_.size();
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
    std::optional<T> popFront() {
        std::optional<T> oldest(std::in_place, std::move_if_noexcept(items_.front()));
        items_.pop();
        return oldest;
    }

    std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::condition_variable not_full_;
    std::queue<T> items_;
    bool closed_ = false;
};

} // namespace rialto
