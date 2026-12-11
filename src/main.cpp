#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 101, 4};

    orders.addOrder(client1_sell);
    orders.addOrder(client2_sell);

    std::cout << orders.hasOrder(client2_sell.key) << std::endl;
    std::cout << orders.cancelAsk(client2_sell.key) << std::endl;
    std::cout << orders.hasOrder(client2_sell.key) << std::endl;
    std::cout << orders.cancelAsk(client2_sell.key) << std::endl;
    std::cout << orders.askQuantityAt(101) << std::endl;

    return 0;
}