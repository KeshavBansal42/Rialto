#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 105, 4};
    rialto::LimitOrder client3_buy{{3, 8}, rialto::Side::Buy, 103, 5};
    
    orders.addOrder(client1_sell);
    orders.addOrder(client2_sell);
    auto trades = orders.matchLimitOrder(client3_buy);
    if(trades.has_value()) {
        for(auto trade: trades.value()) {
            std::cout << trade.price << std::endl;
            std::cout << trade.quantity << std::endl;
        } 
    }
    std::cout << client3_buy.quantity << std::endl;
    std::cout << orders.bestAsk().value() << std::endl;

    return 0;
}