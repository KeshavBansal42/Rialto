#include <iostream>

#include "rialto/order_pool.hpp"

int main() {
    rialto::OrderPool pool{2};
    constexpr rialto::LimitOrder first{{1, 1}, rialto::Side::Buy, 100, 10};
    constexpr rialto::LimitOrder second{{1, 2}, rialto::Side::Sell, 101, 20};
    constexpr rialto::LimitOrder third{{2, 1}, rialto::Side::Buy, 99, 30};

    const auto first_slot = pool.tryStore(first);
    const auto second_slot = pool.tryStore(second);
    if (!first_slot || !second_slot || first_slot == second_slot || pool.tryStore(third)) {
        std::cerr << "Expected a two-slot pool to accept two orders and refuse a third.\n";
        return 1;
    }

    const auto* first_stored = pool.get(*first_slot);
    const auto* second_stored = pool.get(*second_slot);
    if (!first_stored || *first_stored != first || !second_stored || *second_stored != second) {
        std::cerr << "Expected both stored orders to be intact.\n";
        return 1;
    }

    if (!pool.release(*first_slot) || pool.get(*first_slot) || pool.release(*first_slot)) {
        std::cerr << "Expected the released slot to be empty and a second release to fail.\n";
        return 1;
    }

    const auto reused_slot = pool.tryStore(third);
    const auto* reused_order = pool.get(*first_slot);
    if (reused_slot != first_slot || !reused_order || *reused_order != third ||
        pool.get(*second_slot) != second_stored || *second_stored != second || pool.tryStore(first)) {
        std::cerr << "Expected the third order to reuse the first slot and leave the second order intact.\n";
        return 1;
    }
    return 0;
}
