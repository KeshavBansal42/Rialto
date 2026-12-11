#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 101, 4};

    rialto::LimitOrder client3_buy{{3, 7}, rialto::Side::Buy, 103, 5};
    rialto::LimitOrder client4_buy{{4, 7}, rialto::Side::Buy, 103, 0};

    orders.addOrder(client1_sell);
    orders.addOrder(client2_sell);

    auto trade = orders.matchBuyOnce(client3_buy);
    if(trade.has_value()) {
        std::cout << trade.value().sell_key.client_id << std::endl;
        std::cout << trade.value().price << std::endl;
        std::cout << trade.value().quantity << std::endl;
    } else {
        std::cout << "No trade" << std::endl;
    }

    std::cout << orders.askQuantityAt(101) << std::endl;
    std::cout << orders.hasOrder({1,7}) << std::endl;
    std::cout << client3_buy.quantity << std::endl;

    trade = orders.matchBuyOnce(client4_buy);

    if(trade.has_value()) {
        std::cout << trade.value().sell_key.client_id << std::endl;
        std::cout << trade.value().price << std::endl;
        std::cout << trade.value().quantity << std::endl;
    } else {
        std::cout << "No trade" << std::endl;
    }

    return 0;
}