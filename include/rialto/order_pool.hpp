#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "rialto/types.hpp"

namespace rialto {

class OrderPool {
public:
    using SlotIndex = std::size_t;

    explicit OrderPool(std::size_t capacity) : slots_(capacity) {
        for (SlotIndex index = 0; index < slots_.size(); ++index) {
            slots_[index].next_free = index + 1;
        }
    }

    [[nodiscard]] std::optional<SlotIndex> tryStore(const LimitOrder& order) noexcept {
        if (first_free_ >= slots_.size()) {
            return std::nullopt;
        }

        const auto index = first_free_;
        auto& slot = slots_[index];
        slot.order.emplace(order);
        first_free_ = slot.next_free;
        return index;
    }

    // A slot index and pointers to its order are valid only until release.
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
