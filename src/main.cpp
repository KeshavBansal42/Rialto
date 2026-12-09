#include <iostream>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    const rialto::LimitOrder first_buy_at_99{1, rialto::Side::Buy, 99, 3};
    const rialto::LimitOrder first_sell_at_101{2, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder second_sell_at_103{3, rialto::Side::Sell, 103, 5};

    rialto::OrderBook orders;

    if(orders.empty()) std::cout << "Empty" << std::endl;
    else std::cout << "Not Empty" << std::endl;

    if(orders.bestAsk().has_value()) std::cout << orders.bestAsk().value() << std::endl;
    else std::cout << "No sell orders" << std::endl;

    orders.addOrder(first_buy_at_99);
    if(orders.empty()) std::cout << "Empty" << std::endl;
    else std::cout << "Not Empty" << std::endl;
    if(orders.bestAsk().has_value()) std::cout << orders.bestAsk().value() << std::endl;
    else std::cout << "No sell orders" << std::endl;

    orders.addOrder(second_sell_at_103);
    if(orders.bestAsk().has_value()) std::cout << orders.bestAsk().value() << std::endl;
    else std::cout << "No sell orders" << std::endl;

    orders.addOrder(first_sell_at_101);
    if(orders.bestAsk().has_value()) std::cout << orders.bestAsk().value() << std::endl;
    else std::cout << "No sell orders" << std::endl;
}