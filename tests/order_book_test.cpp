#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

#include "rialto/book.hpp"
#include "rialto/types.hpp"

namespace {

bool testLimitBuy() {
    rialto::OrderBook book;
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 105, 4};
    rialto::LimitOrder buy{{3, 8}, rialto::Side::Buy, 103, 5};

    if (!book.addOrder(first_sell) || !book.addOrder(second_sell)) {
        std::cerr << "Could not add the two resting sells.\n";
        return false;
    }

    const auto trades = book.matchLimitOrder(buy);
    if (!trades.has_value()) {
        std::cerr << "Expected the limit buy to be accepted.\n";
        return false;
    }
    if (trades->size() != 1) {
        std::cerr << "Expected one trade, got " << trades->size() << ".\n";
        return false;
    }

    const rialto::Trade& trade = trades->front();
    if (trade.price != 101 || trade.quantity != 3) {
        std::cerr << "Expected 3 units at 101, got " << trade.quantity
                  << " units at " << trade.price << ".\n";
        return false;
    }
    if (buy.quantity != 2 || !book.hasOrder(buy.key)) {
        std::cerr << "Expected 2 units remaining and the buy key in the book.\n";
        return false;
    }
    if (book.bestBid() != 103 || book.bestAsk() != 105) {
        std::cerr << "Expected a best bid of 103 and a best ask of 105.\n";
        return false;
    }

    std::cout << "Limit buy test passed.\n";
    return true;
}

bool testSamePriceFifo() {
    rialto::OrderBook book;
    const rialto::LimitOrder first_sell{{2, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder second_sell{{1, 7}, rialto::Side::Sell, 101, 4};
    rialto::LimitOrder buy{{3, 8}, rialto::Side::Buy, 101, 5};

    if (!book.addOrder(first_sell) || !book.addOrder(second_sell)) {
        std::cerr << "FIFO setup failed to add both sells at 101.\n";
        return false;
    }

    const auto trades = book.matchLimitOrder(buy);
    if (!trades.has_value() || trades->size() != 2) {
        std::cerr << "Expected the FIFO buy to be accepted and produce two trades.\n";
        return false;
    }

    const rialto::Trade& first_trade = (*trades)[0];
    if (first_trade.sell_key != first_sell.key || first_trade.price != 101 ||
        first_trade.quantity != 3) {
        std::cerr << "Expected the first FIFO trade to fill 3 units at 101 with client 2.\n";
        return false;
    }

    const rialto::Trade& second_trade = (*trades)[1];
    if (second_trade.sell_key != second_sell.key || second_trade.price != 101 ||
        second_trade.quantity != 2) {
        std::cerr << "Expected the second FIFO trade to fill 2 units at 101 with client 1.\n";
        return false;
    }

    if (buy.quantity != 0 || book.hasOrder(first_sell.key) ||
        !book.hasOrder(second_sell.key) || book.askQuantityAt(101) != 2) {
        std::cerr << "Expected the buy and first sell to fill, with 2 units left from client 1.\n";
        return false;
    }

    std::cout << "Same-price FIFO test passed.\n";
    return true;
}

bool testRemainingQuantitiesAfterEachFill() {
    rialto::OrderBook book;
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 100, 3};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, 5};
    rialto::LimitOrder buy{{3, 8}, rialto::Side::Buy, 101, 6};

    if (!book.addOrder(first_sell) || !book.addOrder(second_sell)) {
        std::cerr << "Could not add the two sells for the per-fill remaining quantity test.\n";
        return false;
    }

    const auto trades = book.matchLimitOrder(buy);
    if (!trades || trades->size() != 2) {
        std::cerr << "Expected the limit buy to trade against both sells.\n";
        return false;
    }

    const auto& first = (*trades)[0];
    if (first.buy_key != buy.key || first.sell_key != first_sell.key || first.price != 100 ||
        first.quantity != 3 || first.buy_remaining != 3 || first.sell_remaining != 0) {
        std::cerr << "Expected the first fill to leave 3 for the buyer and 0 for the first seller.\n";
        return false;
    }
    const auto& second = (*trades)[1];
    if (second.buy_key != buy.key || second.sell_key != second_sell.key || second.price != 101 ||
        second.quantity != 3 || second.buy_remaining != 0 || second.sell_remaining != 2) {
        std::cerr << "Expected the second fill to leave 0 for the buyer and 2 for the second seller.\n";
        return false;
    }

    const auto resting = book.restingOrder(second_sell.key);
    if (buy.quantity != 0 || book.hasOrder(first_sell.key) || book.hasOrder(buy.key) ||
        book.restingOrderCount() != 1 || !resting || resting->quantity != 2) {
        std::cerr << "Expected only the second seller's 2 remaining units to rest.\n";
        return false;
    }

    std::cout << "Per-fill remaining quantities test passed.\n";
    return true;
}

bool testMarketRemainder() {
    rialto::OrderBook book;
    const rialto::LimitOrder resting_buy{{1, 7}, rialto::Side::Buy, 105, 3};
    rialto::MarketOrder sell{{2, 7}, rialto::Side::Sell, 5};

    if (!book.addOrder(resting_buy)) {
        std::cerr << "Could not add the resting buy for the market sell.\n";
        return false;
    }

    const auto trades = book.matchMarketOrder(sell);
    if (!trades.has_value() || trades->size() != 1) {
        std::cerr << "Expected the market sell to be accepted and produce one trade.\n";
        return false;
    }

    const rialto::Trade& trade = trades->front();
    if (trade.price != 105 || trade.quantity != 3 || trade.buy_remaining != 0 || trade.sell_remaining != 2) {
        std::cerr << "Expected 3 units filled at 105, with 0 left for the buyer and 2 for the seller.\n";
        return false;
    }
    if (sell.quantity != 2) {
        std::cerr << "Expected 2 units cancelled, got " << sell.quantity << ".\n";
        return false;
    }
    if (!book.empty() || book.hasOrder(sell.key) || book.hasOrder(resting_buy.key)) {
        std::cerr << "Expected an empty book with both order keys absent.\n";
        return false;
    }

    std::cout << "Market remainder test passed.\n";
    return true;
}

bool testCancelPartiallyFilledOrder() {
    rialto::OrderBook book;
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, 3};
    rialto::LimitOrder buy{{3, 8}, rialto::Side::Buy, 101, 2};

    if (!book.addOrder(first_sell) || !book.addOrder(second_sell)) {
        std::cerr << "Cancellation setup failed to add both sells at 101.\n";
        return false;
    }

    const auto trades = book.matchLimitOrder(buy);
    if (!trades.has_value() || trades->size() != 1) {
        std::cerr << "Expected one trade to partially fill the first sell.\n";
        return false;
    }
    const rialto::Trade& trade = trades->front();
    if (trade.sell_key != first_sell.key || trade.price != 101 || trade.quantity != 2 ||
        book.askQuantityAt(101) != 5) {
        std::cerr << "Expected a fill of 2 units from client 1 and 5 units left at 101.\n";
        return false;
    }

    if (!book.cancelOrder(first_sell.key)) {
        std::cerr << "Expected cancellation of the partially filled sell to succeed.\n";
        return false;
    }
    if (book.askQuantityAt(101) != 3 || book.hasOrder(first_sell.key) ||
        !book.hasOrder(second_sell.key)) {
        std::cerr << "Expected only client 2's 3 units to remain at 101.\n";
        return false;
    }
    if (book.cancelOrder(first_sell.key) || book.askQuantityAt(101) != 3) {
        std::cerr << "Expected the repeat cancellation to fail with 3 units still at 101.\n";
        return false;
    }

    std::cout << "Partial-fill cancellation test passed.\n";
    return true;
}

bool testOrderIdHistoryAcrossOrderTypes() {
    rialto::OrderBook book;
    rialto::LimitOrder first_buy{{1, 7}, rialto::Side::Buy, 99, 1};
    if (!book.matchLimitOrder(first_buy).has_value() || !book.cancelOrder(first_buy.key) ||
        book.hasOrder(first_buy.key)) {
        std::cerr << "Expected client 1's limit order 7 to be accepted and cancelled.\n";
        return false;
    }

    rialto::LimitOrder resting_sell{{2, 7}, rialto::Side::Sell, 101, 1};
    if (!book.matchLimitOrder(resting_sell).has_value() || book.askQuantityAt(101) != 1) {
        std::cerr << "Expected client 2's sell to rest with 1 unit at 101.\n";
        return false;
    }

    rialto::MarketOrder reused_buy{first_buy.key, rialto::Side::Buy, 1};
    if (book.matchMarketOrder(reused_buy).has_value()) {
        std::cerr << "Expected the market buy reusing order ID 7 to be rejected.\n";
        return false;
    }
    if (book.askQuantityAt(101) != 1 || !book.hasOrder(resting_sell.key)) {
        std::cerr << "Expected client 2's sell to remain after the rejection.\n";
        return false;
    }

    rialto::MarketOrder next_buy{{1, 8}, rialto::Side::Buy, 1};
    const auto trades = book.matchMarketOrder(next_buy);
    if (!trades.has_value() || trades->size() != 1) {
        std::cerr << "Expected the market buy with order ID 8 to be accepted and trade once.\n";
        return false;
    }
    const rialto::Trade& trade = trades->front();
    if (trade.price != 101 || trade.quantity != 1 || trade.sell_key != resting_sell.key ||
        next_buy.quantity != 0 || !book.empty() || book.hasOrder(resting_sell.key)) {
        std::cerr << "Expected order ID 8 to fill the resting sell and leave the book empty.\n";
        return false;
    }

    std::cout << "Shared order ID history test passed.\n";
    return true;
}

bool testInvalidOrdersPreserveBook() {
    rialto::OrderBook book;
    const rialto::LimitOrder bid{{1, 7}, rialto::Side::Buy, 99, 1};
    const rialto::LimitOrder ask{{2, 7}, rialto::Side::Sell, 101, 1};
    if (!book.addOrder(bid) || !book.addOrder(ask)) {
        std::cerr << "Could not set up the invalid-order test.\n";
        return false;
    }

    const rialto::OrderKey rejected_key{3, 9};
    const auto invalid_side = static_cast<rialto::Side>(2);
    rialto::LimitOrder invalid_limits[]{
        {rejected_key, rialto::Side::Sell, 0, 1},
        {rejected_key, rialto::Side::Sell, -1, 1},
        {rejected_key, rialto::Side::Buy, 101, 0},
        {rejected_key, invalid_side, 101, 1},
    };
    for (auto& order : invalid_limits) {
        if (book.matchLimitOrder(order).has_value()) {
            std::cerr << "An invalid limit order was accepted.\n";
            return false;
        }
    }

    rialto::MarketOrder invalid_markets[]{
        {rejected_key, rialto::Side::Buy, 0},
        {rejected_key, invalid_side, 1},
    };
    for (auto& order : invalid_markets) {
        if (book.matchMarketOrder(order).has_value()) {
            std::cerr << "An invalid market order was accepted.\n";
            return false;
        }
    }

    if (book.bestBid() != 99 || book.bestAsk() != 101 || book.askQuantityAt(101) != 1 ||
        !book.hasOrder(bid.key) || !book.hasOrder(ask.key) || book.hasOrder(rejected_key)) {
        std::cerr << "An invalid order changed the book.\n";
        return false;
    }

    rialto::MarketOrder valid_buy{{3, 8}, rialto::Side::Buy, 1};
    const auto trades = book.matchMarketOrder(valid_buy);
    if (!trades.has_value() || trades->size() != 1 || trades->front().sell_key != ask.key ||
        valid_buy.quantity != 0) {
        std::cerr << "Rejected orders must not advance the client's last accepted ID.\n";
        return false;
    }

    std::cout << "Invalid order test passed.\n";
    return true;
}

bool testCancellationIsClientScoped() {
    rialto::OrderBook book;
    rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, 4};
    if (!book.matchLimitOrder(first_sell).has_value() ||
        !book.matchLimitOrder(second_sell).has_value()) {
        std::cerr << "Different clients should be able to use the same order ID.\n";
        return false;
    }

    if (book.cancelOrder({3, 7}) || book.askQuantityAt(101) != 7) {
        std::cerr << "A cancellation for an unrelated client changed the ask.\n";
        return false;
    }
    if (!book.cancelOrder(second_sell.key) || book.askQuantityAt(101) != 3 ||
        !book.hasOrder(first_sell.key) || book.hasOrder(second_sell.key)) {
        std::cerr << "Expected cancellation to remove only client 2's order.\n";
        return false;
    }

    std::cout << "Client-scoped cancellation test passed.\n";
    return true;
}

bool testMarketOrdersOnEmptyBook() {
    rialto::OrderBook book;
    rialto::MarketOrder buy{{1, 7}, rialto::Side::Buy, 3};
    rialto::MarketOrder sell{{1, 8}, rialto::Side::Sell, 4};

    const auto buy_trades = book.matchMarketOrder(buy);
    const auto sell_trades = book.matchMarketOrder(sell);
    if (!buy_trades.has_value() || !buy_trades->empty() || buy.quantity != 3 ||
        !sell_trades.has_value() || !sell_trades->empty() || sell.quantity != 4 ||
        !book.empty() || book.hasOrder(buy.key) || book.hasOrder(sell.key)) {
        std::cerr << "Expected both market orders to expire without fills on an empty book.\n";
        return false;
    }
    if (book.matchMarketOrder(sell).has_value()) {
        std::cerr << "A market order accepted without fills must still consume its ID.\n";
        return false;
    }

    std::cout << "Empty-book market order test passed.\n";
    return true;
}

bool testSnapshotDepthAndQuantities() {
    rialto::OrderBook book;
    const rialto::LimitOrder orders[] = {
        {{1, 1}, rialto::Side::Buy, 99, 2},
        {{1, 2}, rialto::Side::Buy, 100, 4},
        {{2, 1}, rialto::Side::Sell, 102, 3},
        {{2, 2}, rialto::Side::Sell, 101, 5},
        {{3, 1}, rialto::Side::Buy, 100, 6},
    };
    for (const auto& order : orders) {
        if (!book.addOrder(order)) {
            std::cerr << "Could not add a resting order for the snapshot test.\n";
            return false;
        }
    }

    const auto two_levels = book.snapshot(2);
    if (two_levels.bids != std::vector<rialto::BookLevel>{{100, 10}, {99, 2}} ||
        two_levels.asks != std::vector<rialto::BookLevel>{{101, 5}, {102, 3}}) {
        std::cerr << "Expected the two best bids and asks in price order with their total quantities.\n";
        return false;
    }

    const auto top = book.snapshot(1);
    if (top.bids != std::vector<rialto::BookLevel>{{100, 10}} ||
        top.asks != std::vector<rialto::BookLevel>{{101, 5}}) {
        std::cerr << "Expected depth 1 to show just the best bid and ask.\n";
        return false;
    }

    std::cout << "Book snapshot depth and quantity test passed.\n";
    return true;
}

bool testWideLevelQuantity() {
    rialto::OrderBook book;
    const auto maximum_quantity = std::numeric_limits<rialto::Quantity>::max();
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, maximum_quantity};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, maximum_quantity};
    const std::uint64_t expected_total = std::uint64_t{maximum_quantity} * 2;

    if (!book.addOrder(first_sell) || !book.addOrder(second_sell) ||
        book.askQuantityAt(101) != expected_total) {
        std::cerr << "Expected the ask total to hold two maximum-sized quantities.\n";
        return false;
    }
    if (book.snapshot(1).asks != std::vector<rialto::BookLevel>{{101, expected_total}}) {
        std::cerr << "Expected the book snapshot to preserve the wide ask quantity.\n";
        return false;
    }
    if (!book.cancelOrder(first_sell.key) || book.askQuantityAt(101) != maximum_quantity) {
        std::cerr << "Expected one maximum-sized order to remain after cancellation.\n";
        return false;
    }

    std::cout << "Wide level quantity test passed.\n";
    return true;
}

} // namespace

int main() {
    const bool limit_buy_passed = testLimitBuy();
    const bool fifo_passed = testSamePriceFifo();
    const bool fill_remainders_passed = testRemainingQuantitiesAfterEachFill();
    const bool market_remainder_passed = testMarketRemainder();
    const bool cancellation_passed = testCancelPartiallyFilledOrder();
    const bool order_id_history_passed = testOrderIdHistoryAcrossOrderTypes();
    const bool invalid_orders_passed = testInvalidOrdersPreserveBook();
    const bool client_cancellation_passed = testCancellationIsClientScoped();
    const bool empty_market_passed = testMarketOrdersOnEmptyBook();
    const bool snapshot_passed = testSnapshotDepthAndQuantities();
    const bool wide_quantity_passed = testWideLevelQuantity();
    if (!limit_buy_passed || !fifo_passed || !fill_remainders_passed || !market_remainder_passed ||
        !cancellation_passed || !order_id_history_passed || !invalid_orders_passed ||
        !client_cancellation_passed || !empty_market_passed || !snapshot_passed || !wide_quantity_passed) {
        return 1;
    }
    return 0;
}
