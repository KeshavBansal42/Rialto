#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 99, 1};
    orders.addOrder(client1_buy);

    rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 0, 1};
    auto trades = orders.matchLimitOrder(client2_sell);

    if(trades.has_value()) {
        std::cout << trades.value().size() << std::endl;
    } else {
        std::cout << "Invalid order" << std::endl;
    }

    std::cout << orders.bestBid().value() << std::endl;

    return 0;
}