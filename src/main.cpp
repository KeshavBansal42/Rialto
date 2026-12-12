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

    auto trades = orders.matchLimitOrder(client3_sell);

    for(auto trade: trades) {
        std::cout << trade.buy_key.client_id << std::endl;
    }

    std::cout << orders.askQuantityAt(98) << std::endl;

    rialto::LimitOrder client3_buy{{3, 7}, rialto::Side::Buy, 98, 1};

    trades = orders.matchLimitOrder(client3_buy);
    std::cout << trades.size() << std::endl;
    std::cout << orders.askQuantityAt(98) << std::endl;

    return 0;
}