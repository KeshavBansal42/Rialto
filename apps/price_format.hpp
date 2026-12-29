#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include "rialto/types.hpp"

namespace rialto {

// A missing result means the inputs are invalid or the dollar amount is too large.
inline std::optional<std::string> formatPriceDollars(Price price_ticks, std::uint32_t tick_size_cents) {
    if (price_ticks < 0 || tick_size_cents == 0) {
        return std::nullopt;
    }

    constexpr std::uint64_t cents_per_dollar = 100;
    const auto ticks = static_cast<std::uint64_t>(price_ticks);
    // Multiply the remaining ticks separately so total cents need not fit in 64 bits.
    const auto hundreds_of_ticks = ticks / cents_per_dollar;
    const auto remaining_cents = (ticks % cents_per_dollar) * tick_size_cents;
    const auto extra_dollars = remaining_cents / cents_per_dollar;
    if (hundreds_of_ticks > (std::numeric_limits<std::uint64_t>::max() - extra_dollars) / tick_size_cents) {
        return std::nullopt;
    }

    const auto dollars = hundreds_of_ticks * tick_size_cents + extra_dollars;
    const auto cents = remaining_cents % cents_per_dollar;
    return "$" + std::to_string(dollars) + (cents < 10 ? ".0" : ".") + std::to_string(cents);
}

} // namespace rialto
