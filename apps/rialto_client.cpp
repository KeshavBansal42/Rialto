#include "client/fixed_rate_client.hpp"
#include "client/interactive_client.hpp"
#include "client/round_trip_stats.hpp"
#include "socket_fd.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/net/socket_io.hpp"

namespace {

void printUsage(std::ostream& output) {
    output << "Usage: rialto_client [quantity [sample_count]]\n"
              "       rialto_client --interactive [--tick-size-cents <cents>]\n"
              "       rialto_client --fixed-rate <interval-us> <order-count>\n";
}

std::optional<std::span<const std::uint8_t>> receiveFrame(
    int socket_fd, rialto::net::ReceiveBuffer& buffer, std::string_view frame_name) {
    std::array<std::uint8_t, 256> incoming;
    while (true) {
        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::Ready) {
            return buffer.bytes().first(frame.frame_size);
        }
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid " << frame_name << " header.\n";
            return std::nullopt;
        }

        const auto received = ::recv(socket_fd, incoming.data(), incoming.size(), 0);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("recv");
            return std::nullopt;
        }
        if (received == 0) {
            std::cerr << "Server closed before sending a complete " << frame_name << " frame.\n";
            return std::nullopt;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            return std::nullopt;
        }
    }
}

bool parseUnsigned(std::string_view argument, std::uint32_t& value) {
    const auto* end = argument.data() + argument.size();
    const auto parsed = std::from_chars(argument.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

enum class CycleResult { Completed, Rejected, Failed };

CycleResult runOrderAndCancel(int socket_fd, rialto::net::ReceiveBuffer& buffer,
                              std::uint64_t order_id, std::uint32_t quantity,
                              std::chrono::microseconds& round_trip) {
    const auto order = rialto::net::encodeNewLimit(order_id, 0, 100, quantity);
    const auto send_time = std::chrono::steady_clock::now();
    if (!rialto::net::sendAll(socket_fd, order)) {
        return CycleResult::Failed;
    }

    const auto reply = receiveFrame(socket_fd, buffer, "order reply");
    if (!reply) {
        return CycleResult::Failed;
    }
    if (const auto rejected = rialto::net::decodeRejected(*reply)) {
        if (rejected->order_id != order_id) {
            std::cerr << "REJECTED reply has an unexpected order ID.\n";
            return CycleResult::Failed;
        }
        std::cout << "REJECTED order_id=" << rejected->order_id << " reason=" << rejected->reason
                  << " command_sequence=" << rejected->command_sequence
                  << " event_sequence=" << rejected->event_sequence << '\n';
        return CycleResult::Rejected;
    }

    const auto accepted = rialto::net::decodeAccepted(*reply);
    if (!accepted) {
        std::cerr << "Expected an ACCEPTED or REJECTED frame from the server.\n";
        return CycleResult::Failed;
    }
    if (accepted->order_id != order_id) {
        std::cerr << "ACCEPTED reply has an unexpected order ID.\n";
        return CycleResult::Failed;
    }
    buffer.consume(reply->size());

    const auto rested_frame = receiveFrame(socket_fd, buffer, "RESTED");
    if (!rested_frame) {
        return CycleResult::Failed;
    }
    const auto rested = rialto::net::decodeRested(*rested_frame);
    if (!rested) {
        std::cerr << "Expected a RESTED frame from the server.\n";
        return CycleResult::Failed;
    }
    if (rested->order_id != order_id || rested->command_sequence != accepted->command_sequence ||
        rested->event_sequence <= accepted->event_sequence) {
        std::cerr << "RESTED reply has an unexpected order ID or sequence.\n";
        return CycleResult::Failed;
    }

    const auto elapsed = std::chrono::steady_clock::now() - send_time;
    round_trip = std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
    buffer.consume(rested_frame->size());

    std::cout << "ACCEPTED order_id=" << accepted->order_id
              << " command_sequence=" << accepted->command_sequence
              << " event_sequence=" << accepted->event_sequence << '\n';
    std::cout << "RESTED order_id=" << rested->order_id << " remaining=" << rested->remaining
              << " command_sequence=" << rested->command_sequence
              << " event_sequence=" << rested->event_sequence << '\n';
    std::cout << "Order round trip: " << round_trip.count() << " us\n";

    const auto cancel = rialto::net::encodeCancel(order_id);
    if (!rialto::net::sendAll(socket_fd, cancel)) {
        return CycleResult::Failed;
    }

    const auto cancelled_frame = receiveFrame(socket_fd, buffer, "CANCELLED");
    if (!cancelled_frame) {
        return CycleResult::Failed;
    }
    const auto cancelled = rialto::net::decodeCancelled(*cancelled_frame);
    if (!cancelled) {
        std::cerr << "Expected a CANCELLED frame from the server.\n";
        return CycleResult::Failed;
    }

    constexpr std::uint16_t user_cancel_reason = 6;
    if (cancelled->order_id != order_id || cancelled->command_sequence <= rested->command_sequence ||
        cancelled->event_sequence <= rested->event_sequence ||
        cancelled->cancelled_quantity != rested->remaining || cancelled->reason != user_cancel_reason) {
        std::cerr << "CANCELLED reply has an unexpected order ID, sequence, quantity, or reason.\n";
        return CycleResult::Failed;
    }
    buffer.consume(cancelled_frame->size());

    std::cout << "CANCELLED order_id=" << cancelled->order_id
              << " cancelled_quantity=" << cancelled->cancelled_quantity
              << " reason=" << cancelled->reason
              << " command_sequence=" << cancelled->command_sequence
              << " event_sequence=" << cancelled->event_sequence << '\n';
    return CycleResult::Completed;
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string_view first_argument = argc >= 2 ? argv[1] : "";
    if (argc == 2 && first_argument == "--help") {
        printUsage(std::cout);
        return 0;
    }
    const bool interactive = first_argument == "--interactive";
    const bool fixed_rate = first_argument == "--fixed-rate";
    if ((fixed_rate && argc != 4) || (!interactive && !fixed_rate && argc > 3) ||
        (interactive && argc != 2 && (argc != 4 || std::string_view(argv[2]) != "--tick-size-cents"))) {
        printUsage(std::cerr);
        return 1;
    }

    std::optional<std::uint32_t> tick_size_cents;
    if (interactive && argc == 4) {
        std::uint32_t size = 0;
        if (!parseUnsigned(argv[3], size) || size == 0) {
            std::cerr << "Tick size must be a positive 32-bit integer in cents.\n";
            return 1;
        }
        tick_size_cents = size;
    }

    std::uint32_t quantity = 10;
    if (!interactive && !fixed_rate && argc >= 2 && !parseUnsigned(first_argument, quantity)) {
        std::cerr << "Quantity must be a 32-bit unsigned integer.\n";
        return 1;
    }

    std::uint32_t sample_count = 1;
    std::uint32_t interval_us = 0;
    if (fixed_rate && (!parseUnsigned(argv[2], interval_us) || interval_us == 0 ||
                       !parseUnsigned(argv[3], sample_count) || sample_count == 0)) {
        std::cerr << "Fixed-rate interval and order count must be positive 32-bit unsigned integers.\n";
        return 1;
    }
    if (!interactive && argc == 3 && (!parseUnsigned(argv[2], sample_count) || sample_count == 0)) {
        std::cerr << "Sample count must be a positive 32-bit unsigned integer.\n";
        return 1;
    }

    const rialto::SocketFd client_socket(::socket(AF_INET, SOCK_STREAM, 0));
    if (client_socket.get() == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr std::uint16_t port = 9000;
    sockaddr_in server_address{};
    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    server_address.sin_port = htons(port);

    if (::connect(client_socket.get(), reinterpret_cast<const sockaddr*>(&server_address),
                  sizeof(server_address)) == -1) {
        std::perror("connect");
        return 1;
    }

    rialto::net::ReceiveBuffer buffer;
    const auto hello = receiveFrame(client_socket.get(), buffer, "HELLO");
    if (!hello) {
        return 1;
    }
    const auto client_id = rialto::net::decodeHello(*hello);
    if (!client_id) {
        std::cerr << "Expected a HELLO frame from the server.\n";
        return 1;
    }
    buffer.consume(hello->size());

    std::cout << "Client ID: " << *client_id << '\n';
    if (interactive) {
        return rialto::runInteractiveClient(client_socket.get(), buffer, tick_size_cents);
    }
    if (fixed_rate) {
        return rialto::runFixedRateClient(client_socket.get(), buffer, std::chrono::microseconds{interval_us},
                                          sample_count);
    }

    std::vector<std::chrono::microseconds> samples;
    for (std::uint64_t order_id = 1; order_id <= sample_count; ++order_id) {
        std::chrono::microseconds round_trip{};
        switch (runOrderAndCancel(client_socket.get(), buffer, order_id, quantity, round_trip)) {
            case CycleResult::Completed:
                samples.push_back(round_trip);
                break;
            case CycleResult::Rejected:
                return sample_count == 1 ? 0 : 1;
            case CycleResult::Failed:
                return 1;
        }
    }

    const auto summary = rialto::sortAndSummarizeRoundTrips(samples);
    std::cout << "Round trip summary: samples=" << samples.size()
              << " p50=" << std::fixed << std::setprecision(1) << summary.p50_us
              << " us p95=" << summary.p95.count() << " us\n";
    return 0;
}
