#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    rialto::LimitOrder client1_buy{{1, 7}, static_cast<rialto::Side>(2), 99, 1};
    std::cout << orders.addOrder(client1_buy) << std::endl;

    auto trades = orders.matchLimitOrder(client1_buy);
    std::cout << trades.has_value() << std::endl;

    std::cout << orders.empty() << std::endl;

    return 0;
}