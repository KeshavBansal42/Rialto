#pragma once

#include <cstddef>
#include <limits>
#include <new>
#include <optional>
#include <vector>

#include "rialto/types.hpp"

namespace rialto {

class OrderPool {
public:
    using SlotIndex = std::size_t;
    static constexpr SlotIndex no_slot = std::numeric_limits<SlotIndex>::max();

    struct Fifo {
        SlotIndex head = no_slot;
        SlotIndex tail = no_slot;

        [[nodiscard]] bool empty() const noexcept { return head == no_slot; }
    };

    explicit OrderPool(std::size_t capacity) {
        if (capacity > slots_.max_size()) {
            throw std::bad_array_new_length{};
        }
        slots_.resize(capacity);
        for (SlotIndex end = slots_.size(); end > 0; --end) {
            slots_[end - 1].next = first_free_;
            first_free_ = end - 1;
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
        first_free_ = slot.next;
        slot.next = no_slot;
        slot.previous = no_slot;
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

        returnSlot(index);
        return true;
    }

private:
    friend struct OrderBook;
    friend struct OrderBookTestAccess;

    // Append a newly stored slot that does not yet belong to a queue.
    void linkBack(Fifo& fifo, SlotIndex index) noexcept {
        auto& slot = slots_[index];
        slot.previous = fifo.tail;
        if (fifo.empty()) {
            fifo.head = index;
        } else {
            slots_[fifo.tail].next = index;
        }
        fifo.tail = index;
    }

    // Remove a slot from its queue before returning it to the free list.
    void erase(Fifo& fifo, SlotIndex index) noexcept {
        const auto& slot = slots_[index];
        if (slot.previous == no_slot) {
            fifo.head = slot.next;
        } else {
            slots_[slot.previous].next = slot.next;
        }
        if (slot.next == no_slot) {
            fifo.tail = slot.previous;
        } else {
            slots_[slot.next].previous = slot.previous;
        }
        returnSlot(index);
    }

    struct Slot {
        std::optional<LimitOrder> order;
        SlotIndex previous = no_slot;
        // A vacant slot uses this link for the free list.
        SlotIndex next = no_slot;
    };

    void returnSlot(SlotIndex index) noexcept {
        auto& slot = slots_[index];
        slot.order.reset();
        slot.next = first_free_;
        first_free_ = index;
    }

    std::vector<Slot> slots_;
    SlotIndex first_free_ = no_slot;
};

} // namespace rialto
