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
    orders.matchLimitOrder(client3_buy);

    std::cout << orders.bestAsk().value() << std::endl;
    std::cout << orders.bestBid().value() << std::endl;
    std::cout << client3_buy.quantity << std::endl;
    return 0;
}