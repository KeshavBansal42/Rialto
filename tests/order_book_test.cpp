#include <iostream>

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
    if (trade.price != 105 || trade.quantity != 3) {
        std::cerr << "Expected the market sell to fill 3 units at 105.\n";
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

} // namespace

int main() {
    const bool limit_buy_passed = testLimitBuy();
    const bool fifo_passed = testSamePriceFifo();
    const bool market_remainder_passed = testMarketRemainder();
    const bool cancellation_passed = testCancelPartiallyFilledOrder();
    const bool order_id_history_passed = testOrderIdHistoryAcrossOrderTypes();
    if (!limit_buy_passed || !fifo_passed || !market_remainder_passed || !cancellation_passed ||
        !order_id_history_passed) {
        return 1;
    }
    return 0;
}
