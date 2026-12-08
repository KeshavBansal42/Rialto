#include <iostream>
#include "rialto/types.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::Price price = 21;
    rialto::OrderId order = 7;
    rialto::Quantity quantity = 4;
    rialto::Side side = rialto::Side::Sell;

    rialto::LimitOrder limit_order = { order, side, price, quantity };

    std::cout << limit_order.id << std::endl;
    std::cout << (( limit_order.side == rialto::Side::Buy ) ? "Buy" : "Sell") << std::endl;
    std::cout << limit_order.price << std::endl;
    std::cout << limit_order.quantity << std::endl;
}