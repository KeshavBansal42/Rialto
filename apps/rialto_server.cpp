#include "socket_fd.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <span>
#include <utility>
#include <variant>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "rialto/book.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/net/socket_io.hpp"
#include "rialto/types.hpp"

namespace {

constexpr std::uint64_t first_command_sequence = 1;
constexpr std::uint64_t first_event_sequence = 1;

const char* sideName(std::uint8_t wire_side) {
    switch (wire_side) {
        case 0: return "buy";
        case 1: return "sell";
        default: return "invalid";
    }
}

bool rejectLimitOrder(int socket_fd, const rialto::OrderBook& book, const rialto::OrderKey& key) {
    constexpr std::uint16_t invalid_order_reason = 1;
    std::cout << "REJECTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " reason=" << invalid_order_reason << '\n';
    std::cout << "Order book empty: " << (book.empty() ? "yes" : "no") << '\n';

    const auto rejected = rialto::net::encodeRejected(first_command_sequence, first_event_sequence,
                                                     key.order_id, invalid_order_reason);
    return rialto::net::sendAll(socket_fd, rejected);
}

bool submitLimitOrder(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                      const rialto::net::NewLimitFields& fields) {
    const rialto::OrderKey key{client_id, fields.order_id};
    if (fields.wire_side > 1 || !std::in_range<rialto::Price>(fields.price_ticks)) {
        return rejectLimitOrder(socket_fd, book, key);
    }

    rialto::LimitOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? rialto::Side::Buy : rialto::Side::Sell,
        .price = static_cast<rialto::Price>(fields.price_ticks),
        .quantity = fields.quantity,
    };
    const auto trades = book.matchLimitOrder(order);
    if (!trades) {
        return rejectLimitOrder(socket_fd, book, key);
    }

    std::cout << "ACCEPTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " trades=" << trades->size() << '\n';
    const auto resting = book.restingOrder(key);
    if (resting) {
        std::cout << "RESTED client_id=" << resting->key.client_id << " order_id=" << resting->key.order_id
                  << " price_ticks=" << resting->price << " quantity=" << resting->quantity << '\n';
    }
    if (const auto best_bid = book.bestBid()) {
        std::cout << "Best bid: " << *best_bid << '\n';
    }

    const auto accepted = rialto::net::encodeAccepted(first_command_sequence, first_event_sequence,
                                                     key.order_id);
    if (!rialto::net::sendAll(socket_fd, accepted)) {
        return false;
    }
    if (!resting) {
        return true;
    }

    const auto rested = rialto::net::encodeRested(first_command_sequence, first_event_sequence + 1,
                                                 resting->key.order_id, resting->quantity);
    return rialto::net::sendAll(socket_fd, rested);
}

bool handleRequest(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                   const rialto::net::Request& request) {
    if (const auto* limit = std::get_if<rialto::net::NewLimitFields>(&request)) {
        std::cout << "NEW_LIMIT order_id=" << limit->order_id << " side=" << sideName(limit->wire_side)
                  << " price_ticks=" << limit->price_ticks << " quantity=" << limit->quantity << '\n';
        return submitLimitOrder(socket_fd, book, client_id, *limit);
    } else if (const auto* market = std::get_if<rialto::net::NewMarketFields>(&request)) {
        std::cout << "NEW_MARKET order_id=" << market->order_id << " side=" << sideName(market->wire_side)
                  << " quantity=" << market->quantity << '\n';
    } else {
        const auto& cancel = std::get<rialto::net::CancelFields>(request);
        std::cout << "CANCEL order_id=" << cancel.order_id << '\n';
    }
    return true;
}

int receiveRequest(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id) {
    rialto::net::ReceiveBuffer buffer;
    std::array<std::uint8_t, 256> incoming;
    while (true) {
        const auto received = ::recv(socket_fd, incoming.data(), incoming.size(), 0);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("recv");
            return 1;
        }
        if (received == 0) {
            if (buffer.bytes().empty()) {
                return 0;
            }
            std::cerr << "Client closed before sending a complete request.\n";
            return 1;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            return 1;
        }

        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::NeedMore) {
            continue;
        }
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid request header.\n";
            return 1;
        }

        const auto request = rialto::net::decodeRequest(buffer.bytes().first(frame.frame_size));
        if (!request) {
            std::cerr << "Invalid client request.\n";
            return 1;
        }
        return handleRequest(socket_fd, book, client_id, *request) ? 0 : 1;
    }
}

} // namespace

int main() {
    const rialto::SocketFd listener(::socket(AF_INET, SOCK_STREAM, 0));
    if (listener.get() == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr int reuse_address = 1;
    if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &reuse_address,
                     sizeof(reuse_address)) == -1) {
        std::perror("setsockopt SO_REUSEADDR");
        return 1;
    }

    constexpr std::uint16_t port = 9000;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);

    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
        std::perror("bind");
        return 1;
    }

    constexpr int backlog = 8;
    if (::listen(listener.get(), backlog) == -1) {
        std::perror("listen");
        return 1;
    }

    std::cout << "Listening on 127.0.0.1:" << port << std::endl;

    int accepted_fd;
    do {
        accepted_fd = ::accept(listener.get(), nullptr, nullptr);
    } while (accepted_fd == -1 && errno == EINTR);

    const rialto::SocketFd client(accepted_fd);
    if (client.get() == -1) {
        std::perror("accept");
        return 1;
    }

    constexpr rialto::ClientId client_id = 1;
    constexpr auto hello = rialto::net::encodeHello(client_id);
    if (!rialto::net::sendAll(client.get(), hello)) {
        return 1;
    }

    rialto::OrderBook book;
    return receiveRequest(client.get(), book, client_id);
}
