#include <iostream>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    const rialto::LimitOrder first_sell_at_103{1, rialto::Side::Sell, 103, 3};
    const rialto::LimitOrder first_buy_at_97{2, rialto::Side::Buy, 97, 4};
    const rialto::LimitOrder first_buy_at_99{3, rialto::Side::Buy, 99, 4};
    const rialto::LimitOrder first_buy_at_96{4, rialto::Side::Buy, 96, 4};

    rialto::OrderBook orders;

    if(orders.empty()) std::cout << "Empty" << std::endl;
    else std::cout << "Not Empty" << std::endl;

    if(orders.bestBid().has_value()) std::cout << orders.bestBid().value() << std::endl;
    else std::cout << "No buy orders" << std::endl;

    orders.addOrder(first_sell_at_103);
    if(orders.empty()) std::cout << "Empty" << std::endl;
    else std::cout << "Not Empty" << std::endl;
    if(orders.bestBid().has_value()) std::cout << orders.bestBid().value() << std::endl;
    else std::cout << "No buy orders" << std::endl;

    orders.addOrder(first_buy_at_97);
    if(orders.bestBid().has_value()) std::cout << orders.bestBid().value() << std::endl;
    else std::cout << "No buy orders" << std::endl;

    orders.addOrder(first_buy_at_99);
    if(orders.bestBid().has_value()) std::cout << orders.bestBid().value() << std::endl;
    else std::cout << "No buy orders" << std::endl;

    orders.addOrder(first_buy_at_96);
    if(orders.bestBid().has_value()) std::cout << orders.bestBid().value() << std::endl;
    else std::cout << "No buy orders" << std::endl;

    if(orders.bestAsk().has_value()) std::cout << orders.bestAsk().value() << std::endl;
    else std::cout << "No sell orders" << std::endl;
}