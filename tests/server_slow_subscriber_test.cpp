#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>

#include <sys/socket.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "server_test_support.hpp"

namespace {

using namespace rialto::net;

std::optional<std::uint64_t> waitForSubscriberOverflow(int trader_fd, const rialto::test::ServerProcess& server) {
    constexpr std::size_t orders_per_batch = 256;
    constexpr std::size_t max_batches = 512;
    constexpr auto request_bytes = detail::new_limit_frame_size + detail::cancel_frame_size;
    constexpr auto reply_bytes = detail::accepted_frame_size + detail::rested_frame_size + detail::cancelled_frame_size;
    constexpr std::string_view overflow = "Disconnecting client 1 because its reply buffer is full.\n";
    std::array<std::uint8_t, orders_per_batch * request_bytes> requests;
    std::array<std::uint8_t, orders_per_batch * reply_bytes> replies;
    std::uint64_t next_order_id = 1;

    // Drain the trader's private replies after each batch while the subscriber stays paused.
    for (std::size_t batch = 0; batch < max_batches; ++batch) {
        auto position = requests.begin();
        for (std::size_t order = 0; order < orders_per_batch; ++order) {
            const auto buy = encodeNewLimit(next_order_id, 0, 100, 10);
            const auto cancel = encodeCancel(next_order_id);
            position = std::copy(buy.begin(), buy.end(), position);
            position = std::copy(cancel.begin(), cancel.end(), position);
            ++next_order_id;
        }
        if (!sendAll(trader_fd, requests) || !rialto::test::readBytes(trader_fd, replies)) {
            std::cerr << "Expected the trader to get all replies while the subscriber was paused.\n";
            return std::nullopt;
        }
        if (server.readErrors().find(overflow) != std::string_view::npos) {
            return next_order_id;
        }
    }

    std::cerr << "Client 1 did not hit the server's reply buffer limit.\n";
    return std::nullopt;
}

bool drainToDisconnect(int fd) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    std::array<std::uint8_t, 8192> pending;
    while (std::chrono::steady_clock::now() < deadline && rialto::test::waitForInput(fd)) {
        const auto count = ::recv(fd, pending.data(), pending.size(), MSG_DONTWAIT);
        if (count == 0 || (count < 0 && errno == ECONNRESET)) {
            return true;
        }
        if (count < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
            return false;
        }
    }
    return false;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    rialto::test::ServerProcess server(argv[1], /*capture_stderr=*/true);
    if (!server.waitForStartup()) {
        std::cerr << "The test server did not announce that it was listening.\n" << server.readErrors();
        return 1;
    }

    using rialto::test::expectBytes;
    const auto subscriber = rialto::test::connectClient(/*receive_buffer=*/1024);
    if (subscriber.get() == -1 || !expectBytes(subscriber.get(), encodeHello(1)) ||
        !sendAll(subscriber.get(), encodeSubscribe()) ||
        !expectBytes(subscriber.get(), encodeSnapBegin(0)) || !expectBytes(subscriber.get(), encodeSnapEnd(0))) {
        std::cerr << "Expected client 1 to subscribe and receive an empty snapshot before pausing.\n";
        return 1;
    }

    const auto trader = rialto::test::connectClient();
    if (trader.get() == -1 || !expectBytes(trader.get(), encodeHello(2))) {
        std::cerr << "Expected the trader to connect as client 2.\n";
        return 1;
    }
    const auto next_order_id = waitForSubscriberOverflow(trader.get(), server);
    if (!next_order_id) {
        std::cerr << server.readErrors();
        return 1;
    }

    // Each earlier buy/cancel pair used two commands and five events, after the initial subscribe command.
    const auto order_id = *next_order_id;
    const auto buy_command = 2 * order_id;
    const auto accepted_event = 5 * (order_id - 1) + 1;
    constexpr std::uint64_t price = 101;
    constexpr std::uint32_t quantity = 7;
    if (!sendAll(trader.get(), encodeNewLimit(order_id, 0, price, quantity)) ||
        !expectBytes(trader.get(), encodeAccepted(buy_command, accepted_event, order_id)) ||
        !expectBytes(trader.get(), encodeRested(buy_command, accepted_event + 1, order_id, quantity))) {
        std::cerr << "Expected the trader's buy of 7 at 101 to rest after the slow subscriber was dropped.\n";
        return 1;
    }
    if (!drainToDisconnect(subscriber.get())) {
        std::cerr << "Expected the old subscriber connection to close after its queued bytes were read.\n";
        return 1;
    }

    const auto reconnected = rialto::test::connectClient();
    const auto watermark = accepted_event + 2;
    if (reconnected.get() == -1 || !expectBytes(reconnected.get(), encodeHello(3)) ||
        !sendAll(reconnected.get(), encodeSubscribe()) ||
        !expectBytes(reconnected.get(), encodeSnapBegin(watermark)) ||
        !expectBytes(reconnected.get(), encodeSnapLevel(0, price, quantity)) ||
        !expectBytes(reconnected.get(), encodeSnapEnd(watermark))) {
        std::cerr << "Expected the subscriber to reconnect and get a fresh snapshot of bid 7 at 101.\n";
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit() ||
        !rialto::test::expectEof(trader.get()) || !rialto::test::expectEof(reconnected.get())) {
        std::cerr << "Expected clean shutdown with no extra frames.\n" << server.readErrors();
        return 1;
    }
    return 0;
}
