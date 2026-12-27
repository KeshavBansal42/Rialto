#include <array>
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
    using rialto::test::readBytes;
    constexpr std::uint64_t six_unit_order_id = 42;
    constexpr std::uint64_t four_unit_order_id = 43;
    const auto trader = rialto::test::connectClient();
    if (trader.get() == -1 || !expectBytes(trader.get(), encodeHello(1)) ||
        !sendAll(trader.get(), encodeNewLimit(six_unit_order_id, 0, 100, 6)) ||
        !expectBytes(trader.get(), encodeAccepted(1, 1, six_unit_order_id)) ||
        !expectBytes(trader.get(), encodeRested(1, 2, six_unit_order_id, 6))) {
        std::cerr << "Expected client 1's first buy to rest 6 at 100.\n";
        return 1;
    }

    const auto subscriber = rialto::test::connectClient();
    constexpr std::uint64_t watermark = 3;
    if (subscriber.get() == -1 || !expectBytes(subscriber.get(), encodeHello(2)) ||
        !sendAll(subscriber.get(), encodeSubscribe()) ||
        !expectBytes(subscriber.get(), encodeSnapBegin(watermark)) ||
        !expectBytes(subscriber.get(), encodeSnapLevel(0, 100, 6)) ||
        !expectBytes(subscriber.get(), encodeSnapEnd(watermark))) {
        std::cerr << "Expected the subscriber to receive a snapshot of 6 at 100 with watermark 3.\n";
        return 1;
    }

    constexpr std::uint64_t resting_level_sequence = 6;
    if (!sendAll(trader.get(), encodeNewLimit(four_unit_order_id, 0, 100, 4)) ||
        !expectBytes(trader.get(), encodeAccepted(3, 4, four_unit_order_id)) ||
        !expectBytes(trader.get(), encodeRested(3, 5, four_unit_order_id, 4)) ||
        !expectBytes(subscriber.get(), encodeLevel(resting_level_sequence, 0, 100, 10))) {
        std::cerr << "Expected the second buy to rest 4 at 100 and publish a bid LEVEL of 10 at 100.\n";
        return 1;
    }

    std::array<std::uint8_t, detail::level_frame_size> level_frame;
    if (!sendAll(trader.get(), encodeCancel(four_unit_order_id)) ||
        !expectBytes(trader.get(), encodeCancelled(4, 7, four_unit_order_id, 4, 6)) ||
        !readBytes(subscriber.get(), level_frame)) {
        std::cerr << "Expected a four-unit cancel reply and the first LEVEL frame.\n";
        return 1;
    }
    const auto first_level = decodeLevel(level_frame);
    if (!first_level || first_level->wire_side != 0 || first_level->price_ticks != 100 ||
        first_level->aggregate_quantity != 6 || first_level->event_sequence <= resting_level_sequence) {
        std::cerr << "Expected a bid LEVEL of 6 at 100 with a sequence above the resting update.\n";
        return 1;
    }

    if (!sendAll(trader.get(), encodeCancel(six_unit_order_id)) ||
        !expectBytes(trader.get(), encodeCancelled(5, 9, six_unit_order_id, 6, 6)) ||
        !readBytes(subscriber.get(), level_frame)) {
        std::cerr << "Expected a six-unit cancel reply and the second LEVEL frame.\n";
        return 1;
    }
    const auto second_level = decodeLevel(level_frame);
    if (!second_level || second_level->wire_side != 0 || second_level->price_ticks != 100 ||
        second_level->aggregate_quantity != 0 || second_level->event_sequence <= first_level->event_sequence) {
        std::cerr << "Expected a bid LEVEL of 0 at 100 with a sequence above the first update.\n";
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected rialto_server to exit successfully after the snapshot test.\n";
        return 1;
    }
    if (!rialto::test::expectEof(trader.get()) || !rialto::test::expectEof(subscriber.get())) {
        std::cerr << "Expected no extra frames on either connection after shutdown.\n";
        return 1;
    }
    return 0;
}
