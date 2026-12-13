#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 99, 1};
    rialto::LimitOrder client1_buy2{{1, 6}, rialto::Side::Buy, 99, 1};
    rialto::LimitOrder client1_buy3{{1, 8}, rialto::Side::Buy, 99, 1};
    orders.matchLimitOrder(client1_buy);
    orders.cancelOrder(client1_buy.key);

    auto trades = orders.matchLimitOrder(client1_buy);
    std::cout << trades.has_value() << std::endl;

    trades = orders.matchLimitOrder(client1_buy2);
    std::cout << trades.has_value() << std::endl;
    
    trades = orders.matchLimitOrder(client1_buy3);
    std::cout << trades.has_value() << std::endl;

    return 0;
}