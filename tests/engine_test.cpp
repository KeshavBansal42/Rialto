#include <array>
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

bool testLimitPriceBoundsAllowRetryAfterRejection() {
    rialto::Engine engine{rialto::PriceBounds{100, 200}};
    const auto low = engine.processCommand({1, 1, rialto::NewLimitFields{1, 0, 100, 10}});
    const auto high = engine.processCommand({1, 2, rialto::NewLimitFields{2, 0, 200, 5}});
    const rialto::BookSnapshot before_rejections{{{200, 5}, {100, 10}}, {}};
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(low) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(high) ||
        engine.restingOrderCount() != 2 || engine.snapshot(3) != before_rejections) {
        std::cerr << "Expected buys at both price bounds to rest.\n";
        return false;
    }

    constexpr std::array invalid_buys{
        rialto::EngineCommand{1, 3, rialto::NewLimitFields{3, 0, 99, 7}},
        rialto::EngineCommand{1, 4, rialto::NewLimitFields{4, 0, 201, 7}},
    };
    for (const auto& command : invalid_buys) {
        const auto result = engine.processCommand(command);
        const auto* reason = std::get_if<rialto::OrderRejection>(&result);
        if (!reason || static_cast<std::uint16_t>(*reason) != 1 ||
            engine.restingOrderCount() != 2 || engine.snapshot(3) != before_rejections) {
            std::cerr << "Expected the out-of-range buy to get reason 1 and leave the book as it was.\n";
            return false;
        }
    }

    const auto retried = engine.processCommand({1, 5, rialto::NewLimitFields{3, 0, 150, 7}});
    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&retried);
    constexpr rialto::LimitOrder expected_order{{1, 3}, rialto::Side::Buy, 150, 7};
    const rialto::BookSnapshot expected_book{{{200, 5}, {150, 7}, {100, 10}}, {}};
    if (!accepted || accepted->resting != expected_order || engine.restingOrderCount() != 3 ||
        engine.snapshot(3) != expected_book) {
        std::cerr << "Expected the retry with order ID 3 to rest at 150.\n";
        return false;
    }
    return true;
}

bool testMarketBuyPartiallyFillsAndLeavesBookEmpty() {
    rialto::OrderBook book;
    const rialto::OrderKey seller{1, 1};
    const rialto::OrderKey buyer{2, 1};
    if (!book.addOrder({seller, rialto::Side::Sell, 100, 3})) {
        std::cerr << "Expected to seed the book with a sell of 3 units at 100.\n";
        return false;
    }

    const auto result = rialto::processMarketOrder(book, buyer.client_id, {buyer.order_id, 0, 5});
    const auto* accepted = std::get_if<rialto::AcceptedMarketOrder>(&result);
    if (!accepted || accepted->trades.size() != 1 || accepted->unfilled != 2) {
        std::cerr << "Expected one trade and 2 unfilled units from the market buy.\n";
        return false;
    }

    const auto& trade = accepted->trades.front();
    if (trade.buy_key != buyer || trade.sell_key != seller || trade.quantity != 3 ||
        trade.price != 100 || trade.buy_remaining != 2 || trade.sell_remaining != 0) {
        std::cerr << "Expected a trade of 3 units at 100 with 2 left for the buyer and 0 for the seller.\n";
        return false;
    }

    if (accepted->level_updates.size() != 1 || accepted->level_updates.front().side != rialto::Side::Sell ||
        accepted->level_updates.front().price != 100 || accepted->level_updates.front().aggregate_quantity != 0) {
        std::cerr << "Expected an ask update of 0 at 100 after the market buy removed the level.\n";
        return false;
    }

    if (!book.empty() || book.restingOrderCount() != 0) {
        std::cerr << "Expected the book to be empty after the partial market fill.\n";
        return false;
    }
    return true;
}

bool testOnlyOwnerCanCancelRestingOrder() {
    rialto::OrderBook book;
    const rialto::OrderKey owner_key{1, 1};
    if (!book.addOrder({owner_key, rialto::Side::Buy, 100, 10})) {
        std::cerr << "Expected to seed the book with client 1's buy of 10 units at 100.\n";
        return false;
    }

    const auto other_client_result = rialto::processCancelOrder(book, {2, owner_key.order_id});
    const auto* rejection = std::get_if<rialto::OrderRejection>(&other_client_result);
    if (!rejection || static_cast<std::uint16_t>(*rejection) != 3) {
        std::cerr << "Expected client 2's cancellation to be rejected with reason 3.\n";
        return false;
    }

    const auto resting = book.restingOrder(owner_key);
    if (!resting || resting->quantity != 10 || resting->price != 100 ||
        book.restingOrderCount() != 1) {
        std::cerr << "Expected all 10 units of client 1's order to stay at 100 after rejection.\n";
        return false;
    }

    const auto owner_result = rialto::processCancelOrder(book, owner_key);
    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&owner_result);
    if (!cancelled || cancelled->cancelled_quantity != 10) {
        std::cerr << "Expected client 1's cancellation to return 10 units.\n";
        return false;
    }

    if (!book.empty() || book.restingOrderCount() != 0) {
        std::cerr << "Expected the book to be empty after client 1 cancels.\n";
        return false;
    }
    return true;
}

bool testEngineRestsAndCancelsOrder() {
    rialto::Engine engine;
    const rialto::OrderKey key{1, 1};
    const auto placed = engine.processLimitOrder(key.client_id, {key.order_id, 0, 100, 10});
    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&placed);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->key != key || accepted->resting->side != rialto::Side::Buy ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the engine to rest a buy of 10 units at 100.\n";
        return false;
    }

    const auto cancelled = engine.processCancelOrder(key);
    const auto* accepted_cancel = std::get_if<rialto::AcceptedCancelOrder>(&cancelled);
    if (!accepted_cancel || accepted_cancel->cancelled_quantity != 10) {
        std::cerr << "Expected the engine to cancel all 10 resting units.\n";
        return false;
    }

    const auto cancelled_again = engine.processCancelOrder(key);
    const auto* rejection = std::get_if<rialto::OrderRejection>(&cancelled_again);
    if (!rejection || static_cast<std::uint16_t>(*rejection) != 3) {
        std::cerr << "Expected a second cancellation to be rejected with reason 3.\n";
        return false;
    }
    return true;
}

bool testProcessCommandRestsMatchesAndCancels() {
    rialto::Engine engine;
    const rialto::OrderKey buyer{1, 1};
    const rialto::OrderKey seller{2, 1};

    const auto placed = engine.processCommand({
        .client_id = buyer.client_id,
        .command_sequence = 1,
        .payload = rialto::NewLimitFields{buyer.order_id, 0, 100, 10},
    });
    const auto* accepted_limit = std::get_if<rialto::AcceptedLimitOrder>(&placed);
    if (!accepted_limit || !accepted_limit->trades.empty() || !accepted_limit->resting ||
        accepted_limit->resting->key != buyer || accepted_limit->resting->side != rialto::Side::Buy ||
        accepted_limit->resting->price != 100 || accepted_limit->resting->quantity != 10) {
        std::cerr << "Expected the limit command to rest client 1's buy of 10 units at 100.\n";
        return false;
    }

    const auto matched = engine.processCommand({
        .client_id = seller.client_id,
        .command_sequence = 2,
        .payload = rialto::NewMarketFields{seller.order_id, 1, 4},
    });
    const auto* accepted_market = std::get_if<rialto::AcceptedMarketOrder>(&matched);
    if (!accepted_market || accepted_market->trades.size() != 1 || accepted_market->unfilled != 0) {
        std::cerr << "Expected one trade to fill the market sell.\n";
        return false;
    }

    const auto& trade = accepted_market->trades.front();
    if (trade.buy_key != buyer || trade.sell_key != seller || trade.price != 100 ||
        trade.quantity != 4 || trade.buy_remaining != 6 || trade.sell_remaining != 0) {
        std::cerr << "Expected client 2 to sell 4 units at 100 to client 1, leaving 6 on the buy.\n";
        return false;
    }

    const auto cancelled = engine.processCommand({
        .client_id = buyer.client_id,
        .command_sequence = 3,
        .payload = rialto::CancelFields{buyer.order_id},
    });
    const auto* accepted_cancel = std::get_if<rialto::AcceptedCancelOrder>(&cancelled);
    if (!accepted_cancel || accepted_cancel->cancelled_quantity != 6 ||
        engine.restingOrderCount() != 0 || !engine.empty()) {
        std::cerr << "Expected client 1's cancel command to remove the last 6 units and empty the book.\n";
        return false;
    }
    return true;
}

bool testCancelRepliesReportRemainingBidQuantity() {
    rialto::Engine engine;
    const auto larger_buy = engine.processCommand({1, 1, rialto::NewLimitFields{1, 0, 100, 6}});
    const auto smaller_buy = engine.processCommand({1, 2, rialto::NewLimitFields{2, 0, 100, 4}});
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(larger_buy) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(smaller_buy) || engine.restingOrderCount() != 2) {
        std::cerr << "Expected both buys to rest at 100 before cancelling either one.\n";
        return false;
    }

    const auto first_reply = rialto::processEngineCommand(engine, {1, 3, rialto::CancelFields{2}});
    const auto* first_cancel = std::get_if<rialto::AcceptedCancelOrder>(&first_reply.result);
    if (!first_cancel || first_cancel->cancelled_quantity != 4 ||
        first_cancel->level_update.side != rialto::Side::Buy || first_cancel->level_update.price != 100 ||
        first_cancel->level_update.aggregate_quantity != 6) {
        std::cerr << "Expected cancelling 4 units to report a bid of 6 units at 100.\n";
        return false;
    }

    const auto second_reply = rialto::processEngineCommand(engine, {1, 4, rialto::CancelFields{1}});
    const auto* second_cancel = std::get_if<rialto::AcceptedCancelOrder>(&second_reply.result);
    if (!second_cancel || second_cancel->cancelled_quantity != 6 ||
        second_cancel->level_update.side != rialto::Side::Buy || second_cancel->level_update.price != 100 ||
        second_cancel->level_update.aggregate_quantity != 0 || !engine.empty()) {
        std::cerr << "Expected cancelling the last 6 units to report a bid of 0 at 100 and empty the book.\n";
        return false;
    }
    return true;
}

bool testCapacityRejectionAllowsRetryAfterCancel() {
    rialto::Engine engine{2};
    const auto first = engine.processCommand({1, 1, rialto::NewLimitFields{1, 0, 100, 10}});
    const auto second = engine.processCommand({1, 2, rialto::NewLimitFields{2, 0, 99, 5}});
    const rialto::BookSnapshot full_book{{{100, 10}, {99, 5}}, {}};
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(first) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(second) ||
        engine.restingOrderCount() != 2 || engine.snapshot(3) != full_book) {
        std::cerr << "Expected the first two buys to fill the available resting-order slots.\n";
        return false;
    }

    constexpr rialto::NewLimitFields third_buy{3, 0, 101, 7};
    const auto rejected = engine.processCommand({1, 3, third_buy});
    const auto* reason = std::get_if<rialto::OrderRejection>(&rejected);
    if (!reason || static_cast<std::uint16_t>(*reason) != 4 ||
        engine.restingOrderCount() != 2 || engine.snapshot(3) != full_book) {
        std::cerr << "Expected the third buy to be rejected with reason 4 while both earlier buys stayed.\n";
        return false;
    }

    const auto cancelled = engine.processCommand({1, 4, rialto::CancelFields{1}});
    const auto* accepted_cancel = std::get_if<rialto::AcceptedCancelOrder>(&cancelled);
    if (!accepted_cancel || accepted_cancel->cancelled_quantity != 10 || engine.restingOrderCount() != 1) {
        std::cerr << "Expected cancelling order 1 to free a slot.\n";
        return false;
    }

    const auto retried = engine.processCommand({1, 5, third_buy});
    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&retried);
    constexpr rialto::LimitOrder expected_order{{1, 3}, rialto::Side::Buy, 101, 7};
    const rialto::BookSnapshot expected_book{{{101, 7}, {99, 5}}, {}};
    if (!accepted || accepted->resting != expected_order || engine.restingOrderCount() != 2 ||
        engine.snapshot(3) != expected_book) {
        std::cerr << "Expected the retry with order ID 3 to rest alongside order 2.\n";
        return false;
    }
    return true;
}

bool testReusedPoolSlotPreservesFifo() {
    rialto::Engine engine{2};
    constexpr rialto::OrderKey second_buy{1, 2};
    constexpr rialto::OrderKey third_buy{1, 3};
    const auto first = engine.processLimitOrder(1, {1, 0, 100, 10});
    const auto second = engine.processLimitOrder(1, {second_buy.order_id, 0, 100, 5});
    const auto cancelled = engine.processCancelOrder({1, 1});
    const auto third = engine.processLimitOrder(1, {third_buy.order_id, 0, 100, 7});
    const auto* cancel = std::get_if<rialto::AcceptedCancelOrder>(&cancelled);
    const auto* accepted_third = std::get_if<rialto::AcceptedLimitOrder>(&third);
    constexpr rialto::LimitOrder third_order{third_buy, rialto::Side::Buy, 100, 7};
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(first) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(second) || !cancel ||
        cancel->cancelled_quantity != 10 || !accepted_third || accepted_third->resting != third_order ||
        engine.restingOrderCount() != 2) {
        std::cerr << "Expected order 3 to take the slot freed by cancelling order 1.\n";
        return false;
    }

    const auto sell = engine.processMarketOrder(2, {1, 1, 5});
    const auto* accepted_sell = std::get_if<rialto::AcceptedMarketOrder>(&sell);
    const rialto::BookSnapshot expected_book{{{100, 7}}, {}};
    if (!accepted_sell || accepted_sell->trades.size() != 1 ||
        accepted_sell->trades.front().buy_key != second_buy || accepted_sell->trades.front().quantity != 5 ||
        engine.restingOrderCount() != 1 || engine.snapshot(1) != expected_book) {
        std::cerr << "Expected the older order 2 to fill ahead of order 3 in the reused slot.\n";
        return false;
    }
    const auto fourth = engine.processLimitOrder(1, {4, 0, 100, 3});
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(fourth) || engine.restingOrderCount() != 2) {
        std::cerr << "Expected the full fill to release a slot for order 4.\n";
        return false;
    }
    return true;
}

bool testPooledFifoAfterMiddleCancel() {
    rialto::Engine engine{3};
    const auto first = engine.processLimitOrder(1, {1, 0, 100, 10});
    const auto middle = engine.processLimitOrder(1, {2, 0, 100, 20});
    const auto last = engine.processLimitOrder(1, {3, 0, 100, 30});
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(first) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(middle) ||
        !std::holds_alternative<rialto::AcceptedLimitOrder>(last) || engine.restingOrderCount() != 3) {
        std::cerr << "Expected all three buys to rest at the same price.\n";
        return false;
    }
    const auto cancelled = engine.processCancelOrder({1, 2});
    const auto* cancel = std::get_if<rialto::AcceptedCancelOrder>(&cancelled);
    const rialto::BookSnapshot remaining_bids{{{100, 40}}, {}};
    if (!cancel || cancel->cancelled_quantity != 20 || engine.restingOrderCount() != 2 ||
        engine.snapshot(1) != remaining_bids) {
        std::cerr << "Expected cancelling the middle order to leave 40 units across the other two buys.\n";
        return false;
    }

    const auto sell = engine.processMarketOrder(2, {1, 1, 40});
    const auto* accepted = std::get_if<rialto::AcceptedMarketOrder>(&sell);
    if (!accepted || accepted->unfilled != 0 || accepted->trades.size() != 2 ||
        accepted->trades[0].buy_key != rialto::OrderKey{1, 1} || accepted->trades[0].quantity != 10 ||
        accepted->trades[1].buy_key != rialto::OrderKey{1, 3} || accepted->trades[1].quantity != 30 ||
        !engine.empty() || engine.bestBid() || engine.restingOrderCount() != 0) {
        std::cerr << "Expected order 1 to fill before order 3 and remove the price level.\n";
        return false;
    }
    return true;
}

bool testFullBookRejectsLimitBeforeMatching() {
    rialto::Engine engine{1};
    const auto buy = engine.processLimitOrder(1, {1, 0, 100, 10});
    if (!std::holds_alternative<rialto::AcceptedLimitOrder>(buy)) {
        std::cerr << "Expected the buy to occupy the only resting-order slot.\n";
        return false;
    }

    const auto sell = engine.processLimitOrder(2, {1, 1, 100, 10});
    const rialto::BookSnapshot expected_book{{{100, 10}}, {}};
    if (sell != rialto::LimitOrderResult{rialto::OrderRejection::CapacityReached} ||
        engine.snapshot(2) != expected_book) {
        std::cerr << "Expected the crossing limit sell to be rejected before it could fill the bid.\n";
        return false;
    }

    const auto market = engine.processMarketOrder(2, {1, 1, 10});
    const auto* accepted = std::get_if<rialto::AcceptedMarketOrder>(&market);
    if (!accepted || accepted->trades.size() != 1 || accepted->unfilled != 0 || !engine.empty()) {
        std::cerr << "Expected the market sell to clear the full book.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool resting_passed = testLimitBuyRestsOnEmptyBook();
    const bool rejection_passed = testZeroQuantityBuyIsRejected();
    const bool price_bounds_passed = testLimitPriceBoundsAllowRetryAfterRejection();
    const bool market_passed = testMarketBuyPartiallyFillsAndLeavesBookEmpty();
    const bool cancellation_passed = testOnlyOwnerCanCancelRestingOrder();
    const bool engine_passed = testEngineRestsAndCancelsOrder();
    const bool command_passed = testProcessCommandRestsMatchesAndCancels();
    const bool level_update_passed = testCancelRepliesReportRemainingBidQuantity();
    const bool capacity_passed = testCapacityRejectionAllowsRetryAfterCancel();
    const bool pool_fifo_passed = testReusedPoolSlotPreservesFifo();
    const bool middle_cancel_passed = testPooledFifoAfterMiddleCancel();
    const bool market_at_capacity_passed = testFullBookRejectsLimitBeforeMatching();
    const bool passed = resting_passed && rejection_passed && price_bounds_passed && market_passed && cancellation_passed &&
                        engine_passed && command_passed && level_update_passed && capacity_passed && pool_fifo_passed &&
                        middle_cancel_passed && market_at_capacity_passed;
    return passed ? 0 : 1;
}
