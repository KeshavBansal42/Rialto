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

    const auto client = rialto::test::connectClient();
    if (client.get() == -1) {
        return 1;
    }

    using namespace rialto::net;
    using rialto::test::expectBytes;
    constexpr std::uint64_t order_id = 42;
    if (!expectBytes(client.get(), encodeHello(1)) ||
        !sendAll(client.get(), encodeNewLimit(order_id, 0, 100, 10)) ||
        !expectBytes(client.get(), encodeAccepted(1, 1, order_id)) ||
        !expectBytes(client.get(), encodeRested(1, 2, order_id, 10))) {
        std::cerr << "Expected HELLO, then ACCEPTED and RESTED for the buy of 10 at 100.\n";
        return 1;
    }

    if (!server.interrupt() || !rialto::test::expectEof(client.get())) {
        std::cerr << "Expected EOF on the connected client after sending SIGINT.\n";
        return 1;
    }
    if (!server.waitForSuccessfulExit()) {
        std::cerr << "Expected rialto_server to exit with status 0 after SIGINT.\n";
        return 1;
    }
    return 0;
}
