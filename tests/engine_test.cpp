#include <cstdint>
#include <iostream>
#include <variant>

#include "rialto/engine.hpp"

namespace {

bool testLimitBuyRestsOnEmptyBook() {
    rialto::OrderBook book;
    const rialto::OrderKey key{1, 1};
    const auto result = rialto::processLimitOrder(book, key.client_id, {key.order_id, 0, 100, 10});
    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the accepted buy to rest 10 units at 100 without any trades.\n";
        return false;
    }

    const auto stored = book.restingOrder(key);
    if (!stored || stored->price != 100 || stored->quantity != 10 || book.bestBid() != 100 ||
        book.restingOrderCount() != 1) {
        std::cerr << "Expected one stored order with 10 units at 100 and a best bid of 100.\n";
        return false;
    }
    return true;
}

bool testZeroQuantityBuyIsRejected() {
    rialto::OrderBook book;
    const auto result = rialto::processLimitOrder(book, 1, {1, 0, 100, 0});
    const auto* rejection = std::get_if<rialto::OrderRejection>(&result);
    if (!rejection || static_cast<std::uint16_t>(*rejection) != 1) {
        std::cerr << "Expected a zero-quantity buy to be rejected with reason 1.\n";
        return false;
    }
    if (!book.empty() || book.restingOrderCount() != 0) {
        std::cerr << "Expected the book to remain empty after rejection.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool resting_passed = testLimitBuyRestsOnEmptyBook();
    const bool rejection_passed = testZeroQuantityBuyIsRejected();
    return resting_passed && rejection_passed ? 0 : 1;
}
