#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 97, 3};
    const rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 103, 4};

    orders.addOrder(client1_buy);
    orders.addOrder(client2_sell);

    std::cout << orders.cancelOrder(client1_buy.key) << std::endl;
    std::cout << orders.cancelOrder(client2_sell.key) << std::endl;
    std::cout << orders.hasOrder(client1_buy.key) << std::endl;
    std::cout << orders.hasOrder(client2_sell.key) << std::endl;

    return 0;
}