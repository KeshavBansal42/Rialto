#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 97, 3};
    const rialto::LimitOrder client2_buy{{2, 7}, rialto::Side::Buy, 99, 4};

    orders.addOrder(client1_buy);
    orders.addOrder(client2_buy);

    std::cout << orders.hasOrder(client2_buy.key) << std::endl;
    std::cout << orders.bestBid().value() << std::endl;
    std::cout << orders.cancelBid(client2_buy.key) << std::endl;
    std::cout << orders.hasOrder(client2_buy.key) << std::endl;
    std::cout << orders.bestBid().value() << std::endl;
    std::cout << orders.cancelBid(client2_buy.key) << std::endl;

    return 0;
}