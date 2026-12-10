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

    if(orders.hasOrder(client1_sell.key)) std::cout << "Book has the order" << std::endl;
    else std::cout << "Book does not have the order" << std::endl;

    std::cout << orders.addOrder(client1_sell) << std::endl;
    std::cout << orders.askQuantityAt(101) << std::endl;

    std::cout << orders.addOrder(client2_sell) << std::endl;
    std::cout << orders.askQuantityAt(101) << std::endl;

    orders.cancelAsk(client1_sell.price, client1_sell.key);
    if(orders.hasOrder(client1_sell.key)) std::cout << "Book has the order" << std::endl;
    else std::cout << "Book does not have the order" << std::endl;

    return 0;
}