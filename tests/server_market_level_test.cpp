#include <cstdint>
#include <iostream>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "server_test_support.hpp"

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    rialto::test::ServerProcess server(argv[1]);
    if (!server.waitForStartup()) {
        std::cerr << "The test server did not announce that it was listening.\n";
        return 1;
    }

    using namespace rialto::net;
    using rialto::test::expectBytes;
    constexpr std::uint64_t first_buy_id = 1;
    constexpr std::uint64_t second_buy_id = 2;
    constexpr std::uint64_t market_sell_id = 3;
    const auto buyer = rialto::test::connectClient();
    if (buyer.get() == -1 || !expectBytes(buyer.get(), encodeHello(1)) ||
        !sendAll(buyer.get(), encodeNewLimit(first_buy_id, 0, 100, 6)) ||
        !expectBytes(buyer.get(), encodeAccepted(1, 1, first_buy_id)) ||
        !expectBytes(buyer.get(), encodeRested(1, 2, first_buy_id, 6)) ||
        !sendAll(buyer.get(), encodeNewLimit(second_buy_id, 0, 100, 4)) ||
        !expectBytes(buyer.get(), encodeAccepted(2, 4, second_buy_id)) ||
        !expectBytes(buyer.get(), encodeRested(2, 5, second_buy_id, 4))) {
        std::cerr << "Expected buys of 6 and 4 to rest at 100.\n";
        return 1;
    }

    const auto subscriber = rialto::test::connectClient();
    constexpr std::uint64_t watermark = 6;
    if (subscriber.get() == -1 || !expectBytes(subscriber.get(), encodeHello(2)) ||
        !sendAll(subscriber.get(), encodeSubscribe()) ||
        !expectBytes(subscriber.get(), encodeSnapBegin(watermark)) ||
        !expectBytes(subscriber.get(), encodeSnapLevel(0, 100, 10)) ||
        !expectBytes(subscriber.get(), encodeSnapEnd(watermark))) {
        std::cerr << "Expected the subscriber to receive a snapshot of 10 at 100.\n";
        return 1;
    }

    constexpr std::uint64_t market_command = 4;
    constexpr std::uint64_t trade_id = 8;
    if (!sendAll(subscriber.get(), encodeNewMarket(market_sell_id, 1, 4)) ||
        !expectBytes(subscriber.get(), encodeAccepted(market_command, 7, market_sell_id)) ||
        !expectBytes(buyer.get(), encodeFill(market_command, 8, first_buy_id, trade_id, 100, 4, 2)) ||
        !expectBytes(subscriber.get(), encodeFill(market_command, 9, market_sell_id, trade_id, 100, 4, 0))) {
        std::cerr << "Expected a fill of 4 at 100 with 2 left on the first buy.\n";
        return 1;
    }
    if (!expectBytes(subscriber.get(), encodeTrade(10, 100, 4)) ||
        !expectBytes(subscriber.get(), encodeLevel(11, 0, 100, 6))) {
        std::cerr << "Expected one TRADE of 4 at 100 followed by a bid LEVEL of 6 at 100.\n";
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit() ||
        !rialto::test::expectEof(buyer.get()) || !rialto::test::expectEof(subscriber.get())) {
        std::cerr << "Expected clean shutdown with no extra frames on either connection.\n";
        return 1;
    }
    return 0;
}
