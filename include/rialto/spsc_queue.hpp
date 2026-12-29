#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace rialto {

// One producer calls tryPush and one consumer calls tryPop.
template <typename T>
    requires (std::is_trivially_copyable_v<T> && std::copy_constructible<T>)
class SpscQueue {
public:
    explicit SpscQueue(std::size_t capacity) {
        if (capacity >= slots_.max_size()) {
            throw std::length_error("SPSC queue capacity is too large.");
        }
        // The spare slot distinguishes full from empty, leaving capacity usable slots.
        slots_.resize(capacity + 1);
    }

    [[nodiscard]] bool tryPush(const T& value) noexcept {
        const auto write = write_index_.load(std::memory_order_relaxed);
        const auto next = nextIndex(write);
        if (next == read_index_.load(std::memory_order_acquire)) {
            return false;
        }

        slots_[write].emplace(value);
        // Publish the slot after writing its value.
        write_index_.store(next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] std::optional<T> tryPop() noexcept {
        const auto read = read_index_.load(std::memory_order_relaxed);
        if (read == write_index_.load(std::memory_order_acquire)) {
            return std::nullopt;
        }

        const auto value = slots_[read];
        // Let the producer reuse the slot after copying its value.
        read_index_.store(nextIndex(read), std::memory_order_release);
        return value;
    }

private:
    std::size_t nextIndex(std::size_t index) const noexcept {
        return index + 1 == slots_.size() ? 0 : index + 1;
    }

    std::vector<std::optional<T>> slots_;
    std::atomic<std::size_t> write_index_{0};
    std::atomic<std::size_t> read_index_{0};
};

} // namespace rialto
