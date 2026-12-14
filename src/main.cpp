#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 105, 3};
    rialto::LimitOrder client2_buy{{2, 7}, rialto::Side::Buy, 101, 4};
    rialto::MarketOrder client3_sell{{3, 8}, rialto::Side::Sell, 8};
    
    orders.addOrder(client1_buy);
    orders.addOrder(client2_buy);
    auto trades = orders.matchMarketOrder(client3_sell);
    if(trades.has_value()) {
        for(auto trade: trades.value()) {
            std::cout << trade.price << std::endl;
            std::cout << trade.quantity << std::endl;
        }
        std::cout << "Cancelled quantity: " << client3_sell.quantity << std::endl;
    }

    return 0;
}