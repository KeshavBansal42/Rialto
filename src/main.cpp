#include <iostream>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    // rialto::Price price = 21;
    // rialto::OrderId order = 7;
    // rialto::Quantity quantity = 4;
    // rialto::Side side = rialto::Side::Sell;

    // rialto::LimitOrder limit_order = { order, side, price, quantity };

    // std::cout << limit_order.id << std::endl;
    // std::cout << (( limit_order.side == rialto::Side::Buy ) ? "Buy" : "Sell") << std::endl;
    // std::cout << limit_order.price << std::endl;
    // std::cout << limit_order.quantity << std::endl;

    rialto::OrderBook orders;

    // std::cout << ((orders.empty()) ? "Empty" : "Not Empty") << std::endl;
    std::optional<rialto::Price> best_ask = orders.bestAsk();
    if(best_ask.has_value()) std::cout << best_ask.value() << std::endl;
    else std::cout << "No sell orders\n";

    // orders.addOrder(limit_order);

    const rialto::LimitOrder buy_at_99{1, rialto::Side::Buy, 99, 1};
    orders.addOrder(buy_at_99);

    best_ask = orders.bestAsk();
    // std::cout << ((orders.empty()) ? "Empty" : "Not Empty") << std::endl;
    if(best_ask.has_value()) std::cout << best_ask.value() << std::endl;
    else std::cout << "No sell orders\n";
    
    const rialto::LimitOrder sell_at_103{2, rialto::Side::Sell, 103, 1};
    orders.addOrder(sell_at_103);
    
    best_ask = orders.bestAsk();
    // std::cout << ((orders.empty()) ? "Empty" : "Not Empty") << std::endl;
    if(best_ask.has_value()) std::cout << best_ask.value() << std::endl;
    else std::cout << "No sell orders\n";
    
    const rialto::LimitOrder sell_at_101{3, rialto::Side::Sell, 101, 1};
    orders.addOrder(sell_at_101);

    best_ask = orders.bestAsk();
    // std::cout << ((orders.empty()) ? "Empty" : "Not Empty") << std::endl;
    if(best_ask.has_value()) std::cout << best_ask.value() << std::endl;
    else std::cout << "No sell orders\n";

    const rialto::LimitOrder sell_at_104{4, rialto::Side::Sell, 104, 1};
    orders.addOrder(sell_at_104);

    best_ask = orders.bestAsk();
    // std::cout << ((orders.empty()) ? "Empty" : "Not Empty") << std::endl;
    if(best_ask.has_value()) std::cout << best_ask.value() << std::endl;
    else std::cout << "No sell orders\n";
}