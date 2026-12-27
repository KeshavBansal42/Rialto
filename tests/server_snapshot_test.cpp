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
    constexpr std::uint64_t order_id = 42;
    const auto trader = rialto::test::connectClient();
    if (trader.get() == -1 || !expectBytes(trader.get(), encodeHello(1)) ||
        !sendAll(trader.get(), encodeNewLimit(order_id, 0, 100, 10)) ||
        !expectBytes(trader.get(), encodeAccepted(1, 1, order_id)) ||
        !expectBytes(trader.get(), encodeRested(1, 2, order_id, 10))) {
        std::cerr << "Expected client 1's buy of 10 at 100 to rest.\n";
        return 1;
    }

    {
        const auto observer = rialto::test::connectClient();
        constexpr std::uint64_t watermark = 2;
        if (observer.get() == -1 || !expectBytes(observer.get(), encodeHello(2)) ||
            !sendAll(observer.get(), encodeSubscribe()) ||
            !expectBytes(observer.get(), encodeSnapBegin(watermark)) ||
            !expectBytes(observer.get(), encodeSnapLevel(0, 100, 10)) ||
            !expectBytes(observer.get(), encodeSnapEnd(watermark))) {
            std::cerr << "Expected client 2 to receive the snapshot of the bid with watermark 2 on both markers.\n";
            return 1;
        }
    }

    if (!sendAll(trader.get(), encodeCancel(order_id)) ||
        !expectBytes(trader.get(), encodeCancelled(3, 3, order_id, 10, 6))) {
        std::cerr << "Expected the cancel to use command 3 and event 3 after the snapshot.\n";
        return 1;
    }
    if (!server.interrupt() || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected rialto_server to exit successfully after the snapshot test.\n";
        return 1;
    }
    return 0;
}
