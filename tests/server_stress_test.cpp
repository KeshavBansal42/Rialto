#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <latch>
#include <string_view>
#include <syncstream>
#include <thread>

#include <sys/socket.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "server_test_support.hpp"

namespace {

using namespace rialto::net;
constexpr std::uint64_t order_count = 100;

template <std::size_t Count>
bool sendOrderBurst(int fd, rialto::Quantity quantity) {
    constexpr auto pair_size = detail::new_limit_frame_size + detail::cancel_frame_size;
    std::array<std::uint8_t, Count * pair_size> burst;
    auto position = burst.begin();
    for (std::uint64_t order_id = 1; order_id <= Count; ++order_id) {
        const auto buy = encodeNewLimit(order_id, 0, 100, quantity);
        const auto cancel = encodeCancel(order_id);
        position = std::copy(buy.begin(), buy.end(), position);
        position = std::copy(cancel.begin(), cancel.end(), position);
    }

    if (!sendAll(fd, burst)) {
        return false;
    }
    if (::shutdown(fd, SHUT_WR) == -1) {
        std::perror("shutdown");
        return false;
    }
    return true;
}

bool verifyOrderReplies(int fd, rialto::ClientId client_id, rialto::Quantity quantity) {
    using rialto::test::readBytes;
    std::uint64_t previous_command = 0;
    std::uint64_t previous_event = 0;

    for (std::uint64_t order_id = 1; order_id <= order_count; ++order_id) {
        std::array<std::uint8_t, detail::accepted_frame_size> accepted_frame;
        std::array<std::uint8_t, detail::rested_frame_size> rested_frame;
        std::array<std::uint8_t, detail::cancelled_frame_size> cancelled_frame;
        if (!readBytes(fd, accepted_frame) || !readBytes(fd, rested_frame) || !readBytes(fd, cancelled_frame)) {
            std::osyncstream(std::cerr) << "Incomplete replies for client " << client_id
                                        << ", order " << order_id << ".\n";
            return false;
        }

        const auto accepted = decodeAccepted(accepted_frame);
        const auto rested = decodeRested(rested_frame);
        const auto cancelled = decodeCancelled(cancelled_frame);
        if (!accepted || accepted->order_id != order_id || accepted->command_sequence <= previous_command ||
            accepted->event_sequence <= previous_event) {
            std::osyncstream(std::cerr) << "Unexpected ACCEPTED reply for client " << client_id
                                        << ", order " << order_id << ".\n";
            return false;
        }
        if (!rested || rested->order_id != order_id || rested->remaining != quantity ||
            rested->command_sequence != accepted->command_sequence ||
            rested->event_sequence != accepted->event_sequence + 1) {
            std::osyncstream(std::cerr) << "Expected RESTED for " << quantity << " units for client "
                                        << client_id << ", order " << order_id << ".\n";
            return false;
        }
        if (!cancelled || cancelled->order_id != order_id || cancelled->cancelled_quantity != quantity ||
            cancelled->reason != 6 || cancelled->command_sequence <= rested->command_sequence ||
            cancelled->event_sequence <= rested->event_sequence) {
            std::osyncstream(std::cerr) << "Expected CANCELLED for " << quantity << " units for client "
                                        << client_id << ", order " << order_id << ".\n";
            return false;
        }

        previous_command = cancelled->command_sequence;
        previous_event = cancelled->event_sequence;
    }

    if (!rialto::test::expectEof(fd)) {
        std::osyncstream(std::cerr) << "Expected EOF after all replies for client " << client_id << ".\n";
        return false;
    }
    return true;
}

bool testSpscPipeline(const char* server_path) {
    using rialto::test::expectBytes;
    constexpr std::size_t pair_count = 200;
    constexpr rialto::Quantity quantity = 10;

    rialto::test::ServerProcess server(server_path, false, {"--spsc-commands"});
    if (!server.waitForStartup()) {
        std::cerr << "Expected the SPSC server to start.\n";
        return false;
    }
    const auto client = rialto::test::connectClient();
    const auto fd = client.get();
    if (fd == -1 || !expectBytes(fd, encodeHello(1)) || !sendOrderBurst<pair_count>(fd, quantity)) {
        std::cerr << "Expected one client to send all 200 buy/cancel pairs before reading order replies.\n";
        return false;
    }

    for (std::uint64_t order_id = 1; order_id <= pair_count; ++order_id) {
        const auto buy_command = 2 * order_id - 1;
        // The buy and cancel each advance the event sequence with a market-data update.
        const auto accepted_event = 5 * (order_id - 1) + 1;
        if (!expectBytes(fd, encodeAccepted(buy_command, accepted_event, order_id)) ||
            !expectBytes(fd, encodeRested(buy_command, accepted_event + 1, order_id, quantity)) ||
            !expectBytes(fd, encodeCancelled(buy_command + 1, accepted_event + 3, order_id, quantity, 6))) {
            std::cerr << "Expected ACCEPTED, RESTED, and CANCELLED in sequence for order " << order_id << ".\n";
            return false;
        }
    }
    if (!rialto::test::expectEof(fd)) {
        std::cerr << "Expected EOF after exactly 600 order replies.\n";
        return false;
    }
    if (!server.interrupt() || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected the SPSC server to shut down successfully.\n";
        return false;
    }
    if (!server.readOutput().ends_with("Resting orders at disconnect: 0\n")) {
        std::cerr << "Expected the book to be empty after processing the entire burst.\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 3 && std::string_view(argv[2]) == "--spsc-commands") {
        return testSpscPipeline(argv[1]) ? 0 : 1;
    }
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    rialto::test::ServerProcess server(argv[1]);
    if (!server.waitForStartup()) {
        std::cerr << "The test server did not announce that it was listening.\n";
        return 1;
    }

    const auto first = rialto::test::connectClient();
    const auto second = rialto::test::connectClient();
    if (first.get() == -1 || second.get() == -1 ||
        !rialto::test::expectBytes(first.get(), encodeHello(1)) ||
        !rialto::test::expectBytes(second.get(), encodeHello(2))) {
        std::cerr << "Expected separate client IDs 1 and 2.\n";
        return 1;
    }

    std::latch start(2);
    bool first_passed = false;
    std::thread first_client([&] {
        start.arrive_and_wait();
        first_passed = sendOrderBurst<order_count>(first.get(), 10) && verifyOrderReplies(first.get(), 1, 10);
    });
    start.arrive_and_wait();
    const bool second_passed = sendOrderBurst<order_count>(second.get(), 20) && verifyOrderReplies(second.get(), 2, 20);
    first_client.join();
    if (!first_passed || !second_passed) {
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected the server to exit successfully after both clients finished.\n";
        return 1;
    }
    const auto output = server.readOutput();
    constexpr std::string_view disconnect = "Resting orders at disconnect: ";
    const auto last_disconnect = output.rfind(disconnect);
    if (last_disconnect == std::string_view::npos || last_disconnect == output.find(disconnect) ||
        !std::string_view(output).substr(last_disconnect).starts_with("Resting orders at disconnect: 0\n")) {
        std::cerr << "Expected two disconnect reports and an empty book after both clients finished.\n";
        return 1;
    }
    return 0;
}
