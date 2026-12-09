#include <iostream>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    const rialto::LimitOrder first_sell_at_101{1, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder second_sell_at_103{2, rialto::Side::Sell, 103, 3};
    const rialto::LimitOrder third_sell_at_101{3, rialto::Side::Sell, 101, 4};

    rialto::OrderBook orders;
    
    orders.addOrder(first_sell_at_101);
    orders.addOrder(second_sell_at_103);
    orders.addOrder(third_sell_at_101);

    std::cout << orders.askQuantityAt(101) << std::endl;
    std::cout << orders.askQuantityAt(103) << std::endl;
    std::cout << orders.askQuantityAt(102) << std::endl;
    
    return 0;
}