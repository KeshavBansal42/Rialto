#include <iostream>
#include <list>
#include "rialto/types.hpp"
#include "rialto/book.hpp"

int main() {
    std::cout << "Rialto opening...\n";

    rialto::OrderBook orders;

    const rialto::LimitOrder client1_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder client2_sell{{2, 7}, rialto::Side::Sell, 101, 4};

    const rialto::LimitOrder client3_buy{{3, 7}, rialto::Side::Buy, 103, 5};

    orders.addOrder(client1_sell);
    orders.addOrder(client2_sell);

    auto preview = orders.previewBuyTrade(client3_buy);
    if(preview.has_value()) {
        std::cout << preview.value().sell_key.client_id << std::endl;
        std::cout << preview.value().price << std::endl;
        std::cout << preview.value().quantity << std::endl;
    } else {
        std::cout << "Somehting went wrong!" << std::endl;
    }

    return 0;
}