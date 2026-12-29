#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace rialto {

// One producer calls tryPush and one consumer calls tryPop or waitPop.
// Either thread may close the queue. The consumer can still drain it.
template <typename T>
    requires (std::is_trivially_copyable_v<T> && std::copy_constructible<T>)
class SpscQueue {
public:
    explicit SpscQueue(std::size_t capacity) {
        if (capacity >= closed_bit || capacity >= slots_.max_size()) {
            throw std::length_error("SPSC queue capacity is too large.");
        }
        // The spare slot distinguishes full from empty, leaving capacity usable slots.
        slots_.resize(capacity + 1);
    }

    [[nodiscard]] bool tryPush(const T& value) noexcept {
        auto write = write_state_.load(std::memory_order_relaxed);
        if (write & closed_bit) {
            return false;
        }
        const auto next = nextIndex(write);
        if (next == read_index_.load(std::memory_order_acquire)) {
            return false;
        }

        slots_[write].emplace(value);
        // Publish the slot only if close has not set the flag on this same atomic.
        if (!write_state_.compare_exchange_strong(write, next, std::memory_order_release,
                                                  std::memory_order_relaxed)) {
            return false;
        }
        write_state_.notify_one();
        return true;
    }

    [[nodiscard]] std::optional<T> tryPop() noexcept {
        const auto read = read_index_.load(std::memory_order_relaxed);
        const auto state = write_state_.load(std::memory_order_acquire);
        if (read == (state & ~closed_bit)) {
            return std::nullopt;
        }
        return popAt(read);
    }

    [[nodiscard]] std::optional<T> waitPop() noexcept {
        const auto read = read_index_.load(std::memory_order_relaxed);
        for (;;) {
            const auto state = write_state_.load(std::memory_order_acquire);
            if (read != (state & ~closed_bit)) {
                return popAt(read);
            }
            if (state & closed_bit) {
                return std::nullopt;
            }
            write_state_.wait(state, std::memory_order_relaxed);
        }
    }

    void close() noexcept {
        write_state_.fetch_or(closed_bit, std::memory_order_release);
        write_state_.notify_one();
    }

private:
    // Putting the flag in the write index lets close wake a consumer even when the queue stays empty.
    static constexpr std::size_t closed_bit = std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);

    std::optional<T> popAt(std::size_t read) noexcept {
        const auto value = slots_[read];
        // Let the producer reuse the slot after copying its value.
        read_index_.store(nextIndex(read), std::memory_order_release);
        return value;
    }

    std::size_t nextIndex(std::size_t index) const noexcept {
        return index + 1 == slots_.size() ? 0 : index + 1;
    }

    std::vector<std::optional<T>> slots_;
    std::atomic<std::size_t> write_state_{0};
    std::atomic<std::size_t> read_index_{0};
};

} // namespace rialto
