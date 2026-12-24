#include "socket_fd.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <span>
#include <unordered_map>
#include <utility>
#include <variant>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>

#include "rialto/book.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/types.hpp"

namespace {

constexpr rialto::ClientId listener_id = 0;
constexpr std::uint16_t invalid_order_reason = 1;
constexpr std::uint16_t stale_order_id_reason = 2;
constexpr std::uint16_t order_not_found_reason = 3;
constexpr std::uint16_t market_remainder_reason = 5;
constexpr std::uint16_t user_cancel_reason = 6;
constexpr std::size_t reply_limit = 64 * 1024;

class PendingReplies {
public:
    std::span<const std::uint8_t> bytes() const {
        return {storage_.data() + first_, end_ - first_};
    }

    bool append(std::span<const std::uint8_t> reply) {
        const auto pending = bytes();
        if (reply.size() > storage_.size() - pending.size()) {
            return false;
        }
        if (reply.size() > storage_.size() - end_) {
            std::memmove(storage_.data(), pending.data(), pending.size());
            first_ = 0;
            end_ = pending.size();
        }
        std::copy(reply.begin(), reply.end(), storage_.data() + end_);
        end_ += reply.size();
        return true;
    }

    void consume(std::size_t sent) {
        first_ += sent;
        if (first_ == end_) {
            first_ = 0;
            end_ = 0;
        }
    }

private:
    std::array<std::uint8_t, reply_limit> storage_{};
    std::size_t first_ = 0;
    std::size_t end_ = 0;
};

struct ClientConnection {
    explicit ClientConnection(rialto::SocketFd accepted_socket) : socket(std::move(accepted_socket)) {}

    rialto::SocketFd socket;
    rialto::net::ReceiveBuffer buffer;
    PendingReplies replies;
    bool read_closed = false;
};

struct Clients {
    int epoll_fd;
    std::unordered_map<rialto::ClientId, ClientConnection> by_id;
};

bool watchClient(const Clients& clients, int operation, rialto::ClientId client_id,
                 const ClientConnection& connection) {
    epoll_event event{};
    if (!connection.read_closed) {
        event.events = EPOLLIN | EPOLLRDHUP;
    }
    if (!connection.replies.bytes().empty()) {
        event.events |= EPOLLOUT;
    }
    event.data.u64 = client_id;
    if (::epoll_ctl(clients.epoll_fd, operation, connection.socket.get(), &event) == -1) {
        std::perror("epoll_ctl");
        return false;
    }
    return true;
}

void sendToClient(Clients& clients, rialto::ClientId client_id, std::span<const std::uint8_t> bytes) {
    const auto client = clients.by_id.find(client_id);
    if (client == clients.by_id.end()) {
        return;
    }

    auto& connection = client->second;
    const bool was_empty = connection.replies.bytes().empty();
    if (!connection.replies.append(bytes)) {
        std::cerr << "Disconnecting client " << client_id << " because its reply buffer is full.\n";
        clients.by_id.erase(client);
        return;
    }
    if (was_empty && !watchClient(clients, EPOLL_CTL_MOD, client_id, connection)) {
        clients.by_id.erase(client);
    }
}

void flushReplies(Clients& clients, rialto::ClientId client_id) {
    const auto client = clients.by_id.find(client_id);
    if (client == clients.by_id.end()) {
        return;
    }

    auto& connection = client->second;
    for (auto pending = connection.replies.bytes(); !pending.empty(); pending = connection.replies.bytes()) {
        const auto sent = ::send(connection.socket.get(), pending.data(), pending.size(),
                                 MSG_DONTWAIT | MSG_NOSIGNAL);
        if (sent == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return;
            }
            std::perror("send");
            clients.by_id.erase(client);
            return;
        }
        if (sent == 0) {
            std::cerr << "send made no progress\n";
            clients.by_id.erase(client);
            return;
        }
        connection.replies.consume(static_cast<std::size_t>(sent));
    }

    if (connection.read_closed || !watchClient(clients, EPOLL_CTL_MOD, client_id, connection)) {
        clients.by_id.erase(client);
    }
}

const char* sideName(std::uint8_t wire_side) {
    switch (wire_side) {
        case 0: return "buy";
        case 1: return "sell";
        default: return "invalid";
    }
}

void rejectOrder(Clients& clients, const rialto::OrderBook& book, const rialto::OrderKey& key,
                 std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint16_t reason) {
    std::cout << "REJECTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " reason=" << reason << '\n';
    std::cout << "Order book empty: " << (book.empty() ? "yes" : "no") << '\n';

    const auto rejected = rialto::net::encodeRejected(command_sequence, event_sequence, key.order_id, reason);
    sendToClient(clients, key.client_id, rejected);
}

void sendCancelled(Clients& clients, const rialto::OrderKey& key, rialto::Quantity quantity,
                   std::uint16_t reason, std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    std::cout << "CANCELLED client_id=" << key.client_id << " order_id=" << key.order_id
              << " cancelled_quantity=" << quantity << " reason=" << reason << '\n';
    const auto cancelled = rialto::net::encodeCancelled(command_sequence, ++event_sequence, key.order_id,
                                                       quantity, reason);
    sendToClient(clients, key.client_id, cancelled);
}

void sendTradeFills(Clients& clients, const rialto::Trade& trade,
                    std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto price_ticks = static_cast<std::uint64_t>(trade.price);
    // Assign both event numbers even if one of the owners has disconnected.
    const auto buy_event_sequence = ++event_sequence;
    const auto sell_event_sequence = ++event_sequence;
    const auto trade_id = buy_event_sequence;

    const auto buy_fill = rialto::net::encodeFill(command_sequence, buy_event_sequence, trade.buy_key.order_id,
                                                trade_id, price_ticks, trade.quantity, trade.buy_remaining);
    sendToClient(clients, trade.buy_key.client_id, buy_fill);
    const auto sell_fill = rialto::net::encodeFill(command_sequence, sell_event_sequence, trade.sell_key.order_id,
                                                 trade_id, price_ticks, trade.quantity, trade.sell_remaining);
    sendToClient(clients, trade.sell_key.client_id, sell_fill);
}

void sendAcceptedAndFills(Clients& clients, const rialto::OrderKey& key, std::span<const rialto::Trade> trades,
                          std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto accepted = rialto::net::encodeAccepted(command_sequence, ++event_sequence, key.order_id);
    sendToClient(clients, key.client_id, accepted);
    for (const auto& trade : trades) {
        sendTradeFills(clients, trade, command_sequence, event_sequence);
    }
}

void submitLimitOrder(Clients& clients, rialto::OrderBook& book, rialto::ClientId client_id,
                      const rialto::net::NewLimitFields& fields, std::uint64_t command_sequence,
                      std::uint64_t& event_sequence) {
    const rialto::OrderKey key{client_id, fields.order_id};
    if (fields.wire_side > 1 || fields.price_ticks == 0 ||
        !std::in_range<rialto::Price>(fields.price_ticks) || fields.quantity == 0) {
        rejectOrder(clients, book, key, command_sequence, ++event_sequence, invalid_order_reason);
        return;
    }

    rialto::LimitOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? rialto::Side::Buy : rialto::Side::Sell,
        .price = static_cast<rialto::Price>(fields.price_ticks),
        .quantity = fields.quantity,
    };
    const auto trades = book.matchLimitOrder(order);
    if (!trades) {
        rejectOrder(clients, book, key, command_sequence, ++event_sequence, stale_order_id_reason);
        return;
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

    sendAcceptedAndFills(clients, key, *trades, command_sequence, event_sequence);
    if (resting) {
        const auto rested = rialto::net::encodeRested(command_sequence, ++event_sequence,
                                                     resting->key.order_id, resting->quantity);
        sendToClient(clients, key.client_id, rested);
    }
}

void submitMarketOrder(Clients& clients, rialto::OrderBook& book, rialto::ClientId client_id,
                       const rialto::net::NewMarketFields& fields, std::uint64_t command_sequence,
                       std::uint64_t& event_sequence) {
    const rialto::OrderKey key{client_id, fields.order_id};
    if (fields.wire_side > 1 || fields.quantity == 0) {
        rejectOrder(clients, book, key, command_sequence, ++event_sequence, invalid_order_reason);
        return;
    }

    rialto::MarketOrder order{
        .key = key,
        .side = fields.wire_side == 0 ? rialto::Side::Buy : rialto::Side::Sell,
        .quantity = fields.quantity,
    };
    const auto trades = book.matchMarketOrder(order);
    if (!trades) {
        rejectOrder(clients, book, key, command_sequence, ++event_sequence, stale_order_id_reason);
        return;
    }

    std::cout << "ACCEPTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " trades=" << trades->size() << '\n';
    sendAcceptedAndFills(clients, key, *trades, command_sequence, event_sequence);
    if (order.quantity > 0) {
        sendCancelled(clients, key, order.quantity, market_remainder_reason, command_sequence, event_sequence);
    }
}

void cancelRestingOrder(Clients& clients, rialto::OrderBook& book, const rialto::OrderKey& key,
                        std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto resting = book.restingOrder(key);
    if (!resting || !book.cancelOrder(key)) {
        rejectOrder(clients, book, key, command_sequence, ++event_sequence, order_not_found_reason);
        return;
    }

    sendCancelled(clients, key, resting->quantity, user_cancel_reason, command_sequence, event_sequence);
}

void handleRequest(Clients& clients, rialto::OrderBook& book, rialto::ClientId client_id,
                   const rialto::net::Request& request, std::uint64_t command_sequence,
                   std::uint64_t& event_sequence) {
    if (const auto* limit = std::get_if<rialto::net::NewLimitFields>(&request)) {
        std::cout << "NEW_LIMIT order_id=" << limit->order_id << " side=" << sideName(limit->wire_side)
                  << " price_ticks=" << limit->price_ticks << " quantity=" << limit->quantity << '\n';
        submitLimitOrder(clients, book, client_id, *limit, command_sequence, event_sequence);
    } else if (const auto* market = std::get_if<rialto::net::NewMarketFields>(&request)) {
        std::cout << "NEW_MARKET order_id=" << market->order_id << " side=" << sideName(market->wire_side)
                  << " quantity=" << market->quantity << '\n';
        submitMarketOrder(clients, book, client_id, *market, command_sequence, event_sequence);
    } else {
        const auto& cancel = std::get<rialto::net::CancelFields>(request);
        std::cout << "CANCEL order_id=" << cancel.order_id << '\n';
        const rialto::OrderKey key{client_id, cancel.order_id};
        cancelRestingOrder(clients, book, key, command_sequence, event_sequence);
    }
}

void receiveRequests(Clients& clients, rialto::OrderBook& book, rialto::ClientId client_id,
                     std::uint64_t& command_sequence, std::uint64_t& event_sequence) {
    std::array<std::uint8_t, 256> incoming;
    bool read_once = false;
    while (true) {
        const auto client = clients.by_id.find(client_id);
        if (client == clients.by_id.end() || client->second.read_closed) {
            return;
        }

        auto& connection = client->second;
        auto& buffer = connection.buffer;
        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid request header.\n";
            clients.by_id.erase(client);
            return;
        }
        if (frame.status == rialto::net::FrameStatus::Ready) {
            const auto request = rialto::net::decodeRequest(buffer.bytes().first(frame.frame_size));
            if (!request) {
                std::cerr << "Invalid client request.\n";
                clients.by_id.erase(client);
                return;
            }
            buffer.consume(frame.frame_size);
            handleRequest(clients, book, client_id, *request, ++command_sequence, event_sequence);
            continue;
        }

        // One read per readiness event gives other connections a turn.
        if (read_once) {
            return;
        }
        const auto received = ::recv(connection.socket.get(), incoming.data(), incoming.size(), MSG_DONTWAIT);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return;
            }
            std::perror("recv");
            clients.by_id.erase(client);
            return;
        }
        if (received == 0) {
            if (!buffer.bytes().empty()) {
                std::cerr << "Client closed before sending a complete request.\n";
                clients.by_id.erase(client);
                return;
            }
            std::cout << "Resting orders at disconnect: " << book.restingOrderCount() << std::endl;
            connection.read_closed = true;
            if (connection.replies.bytes().empty() || !watchClient(clients, EPOLL_CTL_MOD, client_id, connection)) {
                clients.by_id.erase(client);
            }
            return;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            clients.by_id.erase(client);
            return;
        }
        read_once = true;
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
    listener_event.data.u64 = listener_id;
    if (::epoll_ctl(epoll_fd.get(), EPOLL_CTL_ADD, listener.get(), &listener_event) == -1) {
        std::perror("epoll_ctl");
        return 1;
    }

    std::cout << "Listening on 127.0.0.1:" << port << std::endl;

    rialto::OrderBook book;
    Clients clients{epoll_fd.get(), {}};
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
        if (ready_event.data.u64 != listener_id) {
            const auto client_id = ready_event.data.u64;
            if ((ready_event.events & (EPOLLERR | EPOLLHUP)) != 0) {
                clients.by_id.erase(client_id);
                continue;
            }
            if ((ready_event.events & (EPOLLIN | EPOLLRDHUP)) != 0) {
                receiveRequests(clients, book, client_id, command_sequence, event_sequence);
            }
            if ((ready_event.events & EPOLLOUT) != 0) {
                flushReplies(clients, client_id);
            }
            continue;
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

        rialto::SocketFd socket(accepted_fd);
        const auto client_id = next_client_id++;
        const auto client = clients.by_id.try_emplace(client_id, std::move(socket)).first;
        if (!watchClient(clients, EPOLL_CTL_ADD, client_id, client->second)) {
            clients.by_id.erase(client);
            continue;
        }
        const auto hello = rialto::net::encodeHello(client_id);
        sendToClient(clients, client_id, hello);
    }
}
