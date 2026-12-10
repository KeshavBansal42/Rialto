#include <iostream>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    const rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 101, 4};

    rialto::OrderBook orders;

    orders.addOrder(client1_sell);
    orders.addOrder(client2_sell);

    orders.cancelAsk(101, client2_sell.key);
    std::cout << orders.cancelAsk(101, client2_sell.key) << std::endl;

    std::cout << orders.askQuantityAt(101) << std::endl;
    std::cout << orders.cancelAsk(101, client1_sell.key) << std::endl;
    
    return 0;
}