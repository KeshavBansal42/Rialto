#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_buy{{1, 7}, rialto::Side::Buy, 99, 4};
    const rialto::LimitOrder client2_buy{{2, 7}, rialto::Side::Buy, 101, 3};

    rialto::LimitOrder client3_sell{{3, 7}, rialto::Side::Sell, 98, 8};

    orders.addOrder(client1_buy);
    orders.addOrder(client2_buy);


    while(true) {
        auto trade = orders.matchSellOnce(client3_sell);
        if(!trade.has_value()) break;

        std::cout << trade.value().buy_key.client_id << std::endl;
        std::cout << trade.value().price << std::endl;
        std::cout << trade.value().quantity << std::endl;
    }
    if(client3_sell.quantity>0) orders.addOrder(client3_sell);

    std::cout << orders.askQuantityAt(98) << std::endl;

    return 0;
}