#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder client2_buy{{2, 7}, rialto::Side::Buy, 99, 3};
    const rialto::LimitOrder client3_buy{{3, 7}, rialto::Side::Buy, 101, 3};
    const rialto::LimitOrder client4_sell{{4, 7}, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder client5_sell{{5, 7}, rialto::Side::Sell, 99, 4};

    orders.addOrder(client1_sell);

    std::cout << orders.wouldCross(client2_buy) << std::endl;
    std::cout << orders.wouldCross(client3_buy) << std::endl;

    orders.addOrder(client2_buy);
    std::cout << orders.wouldCross(client4_sell) << std::endl;
    std::cout << orders.wouldCross(client5_sell) << std::endl;

    return 0;
}