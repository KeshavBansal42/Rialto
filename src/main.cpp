#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 105, 3};
    rialto::LimitOrder client2_buy{{2, 7}, rialto::Side::Buy, 101, 4};
    rialto::MarketOrder client3_sell{{3, 8}, rialto::Side::Sell, 5};
    
    orders.addOrder(client1_buy);
    orders.addOrder(client2_buy);
    auto trade = orders.matchMarketSellOnce(client3_sell);
    if(trade.has_value()) {
        std::cout << trade.value().price << std::endl;
        std::cout << trade.value().quantity << std::endl;
    }
    trade = orders.matchMarketSellOnce(client3_sell);
    if(trade.has_value()) {
        std::cout << trade.value().price << std::endl;
        std::cout << trade.value().quantity << std::endl;
    }
    std::cout << orders.bestBid().value() << std::endl;

    return 0;
}