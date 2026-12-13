#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 98, 1};
    rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 98, 1};

    auto trades = orders.matchLimitOrder(client1_sell);
    if(trades.has_value()) {
        std::cout << trades.value().size() << std::endl;
    } else {
        std::cout << "Invalid order" << std::endl;
    }

    trades = orders.matchLimitOrder(client1_buy);
    if(trades.has_value()) {
        std::cout << trades.value().size() << std::endl;
    } else {
        std::cout << "Invalid order" << std::endl;
    }

    std::cout << orders.askQuantityAt(98) << std::endl;

    return 0;
}