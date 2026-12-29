#pragma once

#include <cstddef>
#include <new>
#include <optional>
#include <vector>

#include "rialto/types.hpp"

namespace rialto {

class OrderPool {
public:
    using SlotIndex = std::size_t;

    explicit OrderPool(std::size_t capacity) {
        if (capacity > slots_.max_size()) {
            throw std::bad_array_new_length{};
        }
        slots_.resize(capacity);
        for (SlotIndex index = 0; index < slots_.size(); ++index) {
            slots_[index].next_free = index + 1;
        }
    }

    [[nodiscard]] bool full() const noexcept { return first_free_ >= slots_.size(); }

    [[nodiscard]] std::optional<SlotIndex> tryStore(const LimitOrder& order) noexcept {
        if (full()) {
            return std::nullopt;
        }

        const auto index = first_free_;
        auto& slot = slots_[index];
        slot.order.emplace(order);
        first_free_ = slot.next_free;
        return index;
    }

    // A slot index and pointers to its order are valid only until release.
    [[nodiscard]] LimitOrder* get(SlotIndex index) noexcept {
        return index < slots_.size() && slots_[index].order ? &*slots_[index].order : nullptr;
    }

    [[nodiscard]] const LimitOrder* get(SlotIndex index) const noexcept {
        return index < slots_.size() && slots_[index].order ? &*slots_[index].order : nullptr;
    }

    [[nodiscard]] bool release(SlotIndex index) noexcept {
        if (!get(index)) {
            return false;
        }

        auto& slot = slots_[index];
        slot.order.reset();
        slot.next_free = first_free_;
        first_free_ = index;
        return true;
    }

private:
    struct Slot {
        std::optional<LimitOrder> order;
        SlotIndex next_free = 0;
    };

    std::vector<Slot> slots_;
    // An index equal to the number of slots marks the end of the free list.
    SlotIndex first_free_ = 0;
};

} // namespace rialto
