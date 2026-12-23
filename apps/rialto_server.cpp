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
#include <sys/epoll.h>
#include <sys/socket.h>

#include "rialto/book.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/net/socket_io.hpp"
#include "rialto/types.hpp"

namespace {

constexpr std::uint16_t invalid_order_reason = 1;
constexpr std::uint16_t stale_order_id_reason = 2;
constexpr std::uint16_t order_not_found_reason = 3;
constexpr std::uint16_t market_remainder_reason = 5;
constexpr std::uint16_t user_cancel_reason = 6;

const char* sideName(std::uint8_t wire_side) {
    switch (wire_side) {
        case 0: return "buy";
        case 1: return "sell";
        default: return "invalid";
    }
}

bool rejectOrder(int socket_fd, const rialto::OrderBook& book, const rialto::OrderKey& key,
                 std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint16_t reason) {
    std::cout << "REJECTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " reason=" << reason << '\n';
    std::cout << "Order book empty: " << (book.empty() ? "yes" : "no") << '\n';

    const auto rejected = rialto::net::encodeRejected(command_sequence, event_sequence, key.order_id, reason);
    return rialto::net::sendAll(socket_fd, rejected);
}

bool sendCancelled(int socket_fd, const rialto::OrderKey& key, rialto::Quantity quantity,
                   std::uint16_t reason, std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    std::cout << "CANCELLED client_id=" << key.client_id << " order_id=" << key.order_id
              << " cancelled_quantity=" << quantity << " reason=" << reason << '\n';
    const auto cancelled = rialto::net::encodeCancelled(command_sequence, ++event_sequence, key.order_id,
                                                       quantity, reason);
    return rialto::net::sendAll(socket_fd, cancelled);
}

bool sendTradeFills(int socket_fd, rialto::ClientId client_id, const rialto::Trade& trade,
                    std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto price_ticks = static_cast<std::uint64_t>(trade.price);
    // Assign both event numbers even if one of the owners has disconnected.
    const auto buy_event_sequence = ++event_sequence;
    const auto sell_event_sequence = ++event_sequence;
    const auto trade_id = buy_event_sequence;

    if (trade.buy_key.client_id == client_id) {
        const auto buy_fill = rialto::net::encodeFill(command_sequence, buy_event_sequence, trade.buy_key.order_id,
                                                    trade_id, price_ticks, trade.quantity, trade.buy_remaining);
        if (!rialto::net::sendAll(socket_fd, buy_fill)) {
            return false;
        }
    }

    if (trade.sell_key.client_id != client_id) {
        return true;
    }
    const auto sell_fill = rialto::net::encodeFill(command_sequence, sell_event_sequence, trade.sell_key.order_id,
                                                 trade_id, price_ticks, trade.quantity, trade.sell_remaining);
    return rialto::net::sendAll(socket_fd, sell_fill);
}

bool sendAcceptedAndFills(int socket_fd, const rialto::OrderKey& key, std::span<const rialto::Trade> trades,
                          std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto accepted = rialto::net::encodeAccepted(command_sequence, ++event_sequence, key.order_id);
    if (!rialto::net::sendAll(socket_fd, accepted)) {
        return false;
    }
    for (const auto& trade : trades) {
        if (!sendTradeFills(socket_fd, key.client_id, trade, command_sequence, event_sequence)) {
            return false;
        }
    }
    return true;
}

bool submitLimitOrder(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                      const rialto::net::NewLimitFields& fields, std::uint64_t command_sequence,
                      std::uint64_t& event_sequence) {
    const rialto::OrderKey key{client_id, fields.order_id};
    if (fields.wire_side > 1 || fields.price_ticks == 0 ||
        !std::in_range<rialto::Price>(fields.price_ticks) || fields.quantity == 0) {
        return rejectOrder(socket_fd, book, key, command_sequence, ++event_sequence, invalid_order_reason);
    }

    rialto::LimitOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? rialto::Side::Buy : rialto::Side::Sell,
        .price = static_cast<rialto::Price>(fields.price_ticks),
        .quantity = fields.quantity,
    };
    const auto trades = book.matchLimitOrder(order);
    if (!trades) {
        return rejectOrder(socket_fd, book, key, command_sequence, ++event_sequence, stale_order_id_reason);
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

    if (!sendAcceptedAndFills(socket_fd, key, *trades, command_sequence, event_sequence)) {
        return false;
    }
    if (!resting) {
        return true;
    }

    const auto rested = rialto::net::encodeRested(command_sequence, ++event_sequence,
                                                 resting->key.order_id, resting->quantity);
    return rialto::net::sendAll(socket_fd, rested);
}

bool submitMarketOrder(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                       const rialto::net::NewMarketFields& fields, std::uint64_t command_sequence,
                       std::uint64_t& event_sequence) {
    const rialto::OrderKey key{client_id, fields.order_id};
    if (fields.wire_side > 1 || fields.quantity == 0) {
        return rejectOrder(socket_fd, book, key, command_sequence, ++event_sequence, invalid_order_reason);
    }

    rialto::MarketOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? rialto::Side::Buy : rialto::Side::Sell,
        .quantity = fields.quantity,
    };
    const auto trades = book.matchMarketOrder(order);
    if (!trades) {
        return rejectOrder(socket_fd, book, key, command_sequence, ++event_sequence, stale_order_id_reason);
    }

    std::cout << "ACCEPTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " trades=" << trades->size() << '\n';
    if (!sendAcceptedAndFills(socket_fd, key, *trades, command_sequence, event_sequence)) {
        return false;
    }
    if (order.quantity == 0) {
        return true;
    }
    return sendCancelled(socket_fd, key, order.quantity, market_remainder_reason, command_sequence,
                         event_sequence);
}

bool cancelRestingOrder(int socket_fd, rialto::OrderBook& book, const rialto::OrderKey& key,
                        std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto resting = book.restingOrder(key);
    if (!resting || !book.cancelOrder(key)) {
        return rejectOrder(socket_fd, book, key, command_sequence, ++event_sequence, order_not_found_reason);
    }

    return sendCancelled(socket_fd, key, resting->quantity, user_cancel_reason, command_sequence,
                         event_sequence);
}

bool handleRequest(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                   const rialto::net::Request& request, std::uint64_t command_sequence,
                   std::uint64_t& event_sequence) {
    if (const auto* limit = std::get_if<rialto::net::NewLimitFields>(&request)) {
        std::cout << "NEW_LIMIT order_id=" << limit->order_id << " side=" << sideName(limit->wire_side)
                  << " price_ticks=" << limit->price_ticks << " quantity=" << limit->quantity << '\n';
        return submitLimitOrder(socket_fd, book, client_id, *limit, command_sequence, event_sequence);
    } else if (const auto* market = std::get_if<rialto::net::NewMarketFields>(&request)) {
        std::cout << "NEW_MARKET order_id=" << market->order_id << " side=" << sideName(market->wire_side)
                  << " quantity=" << market->quantity << '\n';
        return submitMarketOrder(socket_fd, book, client_id, *market, command_sequence, event_sequence);
    } else {
        const auto& cancel = std::get<rialto::net::CancelFields>(request);
        std::cout << "CANCEL order_id=" << cancel.order_id << '\n';
        const rialto::OrderKey key{client_id, cancel.order_id};
        return cancelRestingOrder(socket_fd, book, key, command_sequence, event_sequence);
    }
}

void receiveRequests(int socket_fd, rialto::OrderBook& book, rialto::ClientId client_id,
                     std::uint64_t& command_sequence, std::uint64_t& event_sequence) {
    rialto::net::ReceiveBuffer buffer;
    std::array<std::uint8_t, 256> incoming;
    while (true) {
        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid request header.\n";
            return;
        }
        if (frame.status == rialto::net::FrameStatus::Ready) {
            const auto request = rialto::net::decodeRequest(buffer.bytes().first(frame.frame_size));
            if (!request) {
                std::cerr << "Invalid client request.\n";
                return;
            }
            if (!handleRequest(socket_fd, book, client_id, *request, ++command_sequence, event_sequence)) {
                return;
            }
            buffer.consume(frame.frame_size);
            continue;
        }

        const auto received = ::recv(socket_fd, incoming.data(), incoming.size(), 0);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("recv");
            return;
        }
        if (received == 0) {
            if (buffer.bytes().empty()) {
                std::cout << "Resting orders at disconnect: " << book.restingOrderCount() << std::endl;
                return;
            }
            std::cerr << "Client closed before sending a complete request.\n";
            return;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            return;
        }
    }
}

} // namespace

int main() {
    const rialto::SocketFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0));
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

    const rialto::SocketFd epoll_fd(::epoll_create1(EPOLL_CLOEXEC));
    if (epoll_fd.get() == -1) {
        std::perror("epoll_create1");
        return 1;
    }

    epoll_event listener_event{};
    listener_event.events = EPOLLIN;
    listener_event.data.fd = listener.get();
    if (::epoll_ctl(epoll_fd.get(), EPOLL_CTL_ADD, listener.get(), &listener_event) == -1) {
        std::perror("epoll_ctl");
        return 1;
    }

    std::cout << "Listening on 127.0.0.1:" << port << std::endl;

    rialto::OrderBook book;
    rialto::ClientId next_client_id = 1;
    std::uint64_t command_sequence = 0;
    std::uint64_t event_sequence = 0;
    while (true) {
        epoll_event ready_event{};
        if (::epoll_wait(epoll_fd.get(), &ready_event, 1, -1) == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("epoll_wait");
            return 1;
        }
        if ((ready_event.events & EPOLLIN) == 0) {
            std::cerr << "Unexpected event on the listening socket.\n";
            return 1;
        }

        int accepted_fd;
        do {
            accepted_fd = ::accept(listener.get(), nullptr, nullptr);
        } while (accepted_fd == -1 && errno == EINTR);

        if (accepted_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            std::perror("accept");
            return 1;
        }

        const rialto::SocketFd client(accepted_fd);
        const auto client_id = next_client_id++;
        const auto hello = rialto::net::encodeHello(client_id);
        if (rialto::net::sendAll(client.get(), hello)) {
            receiveRequests(client.get(), book, client_id, command_sequence, event_sequence);
        }
    }
}
