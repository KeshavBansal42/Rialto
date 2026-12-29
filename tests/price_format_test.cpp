#include <cstdint>
#include <iostream>
#include <limits>

#include "price_format.hpp"

int main() {
    constexpr std::uint32_t tick_size_cents = 5;
    if (rialto::formatPriceDollars(100, tick_size_cents) != "$5.00" ||
        rialto::formatPriceDollars(101, tick_size_cents) != "$5.05") {
        std::cerr << "Expected 100 and 101 five-cent ticks to display as $5.00 and $5.05.\n";
        return 1;
    }

    constexpr auto max_price = std::numeric_limits<rialto::Price>::max();
    if (rialto::formatPriceDollars(max_price, tick_size_cents) != "$461168601842738790.35" ||
        rialto::formatPriceDollars(max_price, std::numeric_limits<std::uint32_t>::max())) {
        std::cerr << "Expected exact formatting for a large price and rejection on overflow.\n";
        return 1;
    }
    if (rialto::formatPriceDollars(-1, tick_size_cents) || rialto::formatPriceDollars(100, 0)) {
        std::cerr << "Expected rejection for a negative price or a zero tick size.\n";
        return 1;
    }
    return 0;
}
