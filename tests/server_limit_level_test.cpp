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
    constexpr std::uint64_t buy_id = 1;
    constexpr std::uint64_t sell_id = 2;
    const auto buyer = rialto::test::connectClient();
    if (buyer.get() == -1 || !expectBytes(buyer.get(), encodeHello(1)) ||
        !sendAll(buyer.get(), encodeNewLimit(buy_id, 0, 100, 4)) ||
        !expectBytes(buyer.get(), encodeAccepted(1, 1, buy_id)) ||
        !expectBytes(buyer.get(), encodeRested(1, 2, buy_id, 4))) {
        std::cerr << "Expected a buy of 4 to rest at 100.\n";
        return 1;
    }

    const auto subscriber = rialto::test::connectClient();
    constexpr std::uint64_t watermark = 3;
    if (subscriber.get() == -1 || !expectBytes(subscriber.get(), encodeHello(2)) ||
        !sendAll(subscriber.get(), encodeSubscribe()) ||
        !expectBytes(subscriber.get(), encodeSnapBegin(watermark)) ||
        !expectBytes(subscriber.get(), encodeSnapLevel(0, 100, 4)) ||
        !expectBytes(subscriber.get(), encodeSnapEnd(watermark))) {
        std::cerr << "Expected the subscriber to receive a snapshot of 4 at 100.\n";
        return 1;
    }

    constexpr std::uint64_t sell_command = 3;
    constexpr std::uint64_t trade_id = 5;
    if (!sendAll(subscriber.get(), encodeNewLimit(sell_id, 1, 100, 6)) ||
        !expectBytes(subscriber.get(), encodeAccepted(sell_command, 4, sell_id)) ||
        !expectBytes(buyer.get(), encodeFill(sell_command, 5, buy_id, trade_id, 100, 4, 0)) ||
        !expectBytes(subscriber.get(), encodeFill(sell_command, 6, sell_id, trade_id, 100, 4, 2)) ||
        !expectBytes(subscriber.get(), encodeTrade(7, 100, 4)) ||
        !expectBytes(subscriber.get(), encodeRested(sell_command, 8, sell_id, 2))) {
        std::cerr << "Expected the limit sell to report a trade of 4 at 100 and rest its remaining 2.\n";
        return 1;
    }
    if (!expectBytes(subscriber.get(), encodeLevel(9, 0, 100, 0)) ||
        !expectBytes(subscriber.get(), encodeLevel(10, 1, 100, 2))) {
        std::cerr << "Expected the subscriber to receive bid 0 at 100 followed by ask 2 at 100.\n";
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit() ||
        !rialto::test::expectEof(buyer.get()) || !rialto::test::expectEof(subscriber.get())) {
        std::cerr << "Expected clean shutdown with no extra frames on either connection.\n";
        return 1;
    }
    return 0;
}
