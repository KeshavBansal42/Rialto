#include "socket_fd.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include "rialto/engine_worker.hpp"
#include "rialto/journal/writer.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/net/event_fd.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/spsc_queue.hpp"
#include "rialto/types.hpp"

namespace {

constexpr rialto::ClientId listener_id = 0;
constexpr auto reply_event_id = std::numeric_limits<std::uint64_t>::max();
constexpr auto shutdown_event_id = reply_event_id - 1;
constexpr auto shutdown_flush_timeout = std::chrono::seconds{2};
constexpr std::uint16_t market_remainder_reason = 5;
constexpr std::uint16_t user_cancel_reason = 6;
constexpr std::size_t reply_limit = 64 * 1024;
constexpr auto snapshot_marker_bytes = rialto::net::encodeSnapBegin(0).size();
constexpr auto snapshot_level_bytes = rialto::net::encodeSnapLevel(0, 0, 0).size();
constexpr auto max_snapshot_levels = (reply_limit - 2 * snapshot_marker_bytes) / snapshot_level_bytes;
constexpr std::size_t command_queue_capacity = 64;
constexpr std::size_t reply_queue_capacity = 64;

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
    std::size_t commands_in_flight = 0;
    bool read_closed = false;
    bool read_paused = false;
    bool subscribed = false;
};

struct Clients {
    int epoll_fd;
    std::unordered_map<rialto::ClientId, ClientConnection> by_id;
    std::deque<rialto::ClientId> paused_readers;
    std::size_t resting_order_count = 0;
    std::uint64_t completed_command_sequence = 0;
    bool shutting_down = false;
};

bool watchReadable(int epoll_fd, int fd, std::uint64_t event_id) {
    epoll_event event{};
    event.events = EPOLLIN;
    event.data.u64 = event_id;
    if (::epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event) == -1) {
        std::perror("epoll_ctl");
        return false;
    }
    return true;
}

bool watchClient(const Clients& clients, int operation, rialto::ClientId client_id,
                 const ClientConnection& connection) {
    epoll_event event{};
    if (!clients.shutting_down && !connection.read_closed && !connection.read_paused) {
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

void refreshClientWatch(Clients& clients, rialto::ClientId client_id) {
    const auto client = clients.by_id.find(client_id);
    if (client == clients.by_id.end()) {
        return;
    }

    const auto& connection = client->second;
    if (!clients.shutting_down && connection.read_closed && connection.commands_in_flight == 0 &&
        connection.replies.bytes().empty()) {
        std::cout << "Resting orders at disconnect: " << clients.resting_order_count << std::endl;
        clients.by_id.erase(client);
    } else if (!watchClient(clients, EPOLL_CTL_MOD, client_id, connection)) {
        clients.by_id.erase(client);
    }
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

    refreshClientWatch(clients, client_id);
}

const char* sideName(std::uint8_t wire_side) {
    switch (wire_side) {
        case 0: return "buy";
        case 1: return "sell";
        default: return "invalid";
    }
}

void rejectOrder(Clients& clients, const rialto::OrderKey& key, const rialto::EngineReply& reply,
                 std::uint64_t event_sequence, std::uint16_t reason) {
    std::cout << "REJECTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " reason=" << reason << '\n';
    std::cout << "Order book empty: " << (reply.resting_order_count == 0 ? "yes" : "no") << '\n';

    const auto rejected = rialto::net::encodeRejected(reply.command_sequence, event_sequence, key.order_id, reason);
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

void sendToSubscribers(Clients& clients, std::span<const std::uint8_t> frame) {
    for (auto client = clients.by_id.begin(); client != clients.by_id.end();) {
        // Advance first because sending to a slow subscriber can erase its connection.
        const auto recipient = client++;
        if (recipient->second.subscribed) {
            sendToClient(clients, recipient->first, frame);
        }
    }
}

void publishLevelUpdate(Clients& clients, const rialto::LevelUpdate& update, std::uint64_t& event_sequence) {
    const std::uint8_t wire_side = update.side == rialto::Side::Buy ? 0 : 1;
    const auto frame = rialto::net::encodeLevel(++event_sequence, wire_side, static_cast<std::uint64_t>(update.price),
                                                update.aggregate_quantity);
    sendToSubscribers(clients, frame);
}

void sendTradeEvents(Clients& clients, const rialto::Trade& trade,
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

    const auto trade_frame = rialto::net::encodeTrade(++event_sequence, price_ticks, trade.quantity);
    sendToSubscribers(clients, trade_frame);
}

void sendAcceptedAndTradeEvents(Clients& clients, const rialto::OrderKey& key, std::span<const rialto::Trade> trades,
                                std::uint64_t command_sequence, std::uint64_t& event_sequence) {
    const auto accepted = rialto::net::encodeAccepted(command_sequence, ++event_sequence, key.order_id);
    sendToClient(clients, key.client_id, accepted);
    for (const auto& trade : trades) {
        sendTradeEvents(clients, trade, command_sequence, event_sequence);
    }
}

void sendLimitResult(Clients& clients, const rialto::OrderKey& key, const rialto::EngineReply& reply,
                     const rialto::AcceptedLimitOrder& result, std::uint64_t& event_sequence) {
    const auto& [trades, resting, resting_level_update, matched_level_updates] = result;
    std::cout << "ACCEPTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " trades=" << trades.size() << '\n';
    if (resting) {
        std::cout << "RESTED client_id=" << resting->key.client_id << " order_id=" << resting->key.order_id
                  << " price_ticks=" << resting->price << " quantity=" << resting->quantity << '\n';
    }
    if (reply.best_bid) {
        std::cout << "Best bid: " << *reply.best_bid << '\n';
    }

    sendAcceptedAndTradeEvents(clients, key, trades, reply.command_sequence, event_sequence);
    if (resting) {
        const auto rested = rialto::net::encodeRested(reply.command_sequence, ++event_sequence,
                                                     resting->key.order_id, resting->quantity);
        sendToClient(clients, key.client_id, rested);
    }
    for (const auto& update : matched_level_updates) {
        publishLevelUpdate(clients, update, event_sequence);
    }
    if (resting_level_update) {
        publishLevelUpdate(clients, *resting_level_update, event_sequence);
    }
}

void sendMarketResult(Clients& clients, const rialto::OrderKey& key, const rialto::EngineReply& reply,
                      const rialto::AcceptedMarketOrder& result, std::uint64_t& event_sequence) {
    const auto& [trades, unfilled, level_updates] = result;
    std::cout << "ACCEPTED client_id=" << key.client_id << " order_id=" << key.order_id
              << " trades=" << trades.size() << '\n';
    sendAcceptedAndTradeEvents(clients, key, trades, reply.command_sequence, event_sequence);
    if (unfilled > 0) {
        sendCancelled(clients, key, unfilled, market_remainder_reason, reply.command_sequence, event_sequence);
    }
    for (const auto& update : level_updates) {
        publishLevelUpdate(clients, update, event_sequence);
    }
}

void logRequest(const rialto::net::Request& payload) {
    if (const auto* limit = std::get_if<rialto::NewLimitFields>(&payload)) {
        std::cout << "NEW_LIMIT order_id=" << limit->order_id << " side=" << sideName(limit->wire_side)
                  << " price_ticks=" << limit->price_ticks << " quantity=" << limit->quantity << '\n';
    } else if (const auto* market = std::get_if<rialto::NewMarketFields>(&payload)) {
        std::cout << "NEW_MARKET order_id=" << market->order_id << " side=" << sideName(market->wire_side)
                  << " quantity=" << market->quantity << '\n';
    } else if (const auto* cancel = std::get_if<rialto::CancelFields>(&payload)) {
        std::cout << "CANCEL order_id=" << cancel->order_id << '\n';
    } else {
        std::cout << "SUBSCRIBE\n";
    }
}

rialto::CommandPayload toCommandPayload(const rialto::net::Request& request) {
    return std::visit([](const auto& fields) -> rialto::CommandPayload {
        if constexpr (std::is_same_v<std::decay_t<decltype(fields)>, rialto::net::SubscribeFields>) {
            // The extra level lets the gateway detect a snapshot that cannot fit in its reply buffer.
            return rialto::SnapshotRequest{max_snapshot_levels + 1};
        } else {
            return fields;
        }
    }, request);
}

void sendSnapshot(Clients& clients, rialto::ClientId client_id, const rialto::BookSnapshot& snapshot,
                  std::uint64_t watermark) {
    const auto client = clients.by_id.find(client_id);
    if (client == clients.by_id.end()) {
        return;
    }

    const auto level_count = snapshot.bids.size() + snapshot.asks.size();
    const auto snapshot_bytes = 2 * snapshot_marker_bytes + level_count * snapshot_level_bytes;
    if (snapshot_bytes > reply_limit - client->second.replies.bytes().size()) {
        std::cerr << "Disconnecting client " << client_id << " because its snapshot exceeds the reply buffer.\n";
        clients.by_id.erase(client);
        return;
    }

    sendToClient(clients, client_id, rialto::net::encodeSnapBegin(watermark));
    const auto send_levels = [&](std::span<const rialto::BookLevel> levels, std::uint8_t wire_side) {
        for (const auto& level : levels) {
            const auto frame = rialto::net::encodeSnapLevel(wire_side, static_cast<std::uint64_t>(level.price),
                                                            level.quantity);
            sendToClient(clients, client_id, frame);
        }
    };
    send_levels(snapshot.bids, 0);
    send_levels(snapshot.asks, 1);
    sendToClient(clients, client_id, rialto::net::encodeSnapEnd(watermark));
    const auto subscriber = clients.by_id.find(client_id);
    if (subscriber != clients.by_id.end()) {
        subscriber->second.subscribed = true;
    }
}

void sendEngineReply(Clients& clients, const rialto::EngineReply& reply, std::uint64_t& event_sequence) {
    if (const auto* snapshot = std::get_if<rialto::BookSnapshot>(&reply.result)) {
        // Replies reach the gateway in command order, after earlier replies have taken their event sequences.
        sendSnapshot(clients, reply.client_id, *snapshot, event_sequence);
        return;
    }
    if (!reply.order_id) {
        return;
    }

    const rialto::OrderKey key{reply.client_id, *reply.order_id};
    if (const auto* rejection = std::get_if<rialto::OrderRejection>(&reply.result)) {
        rejectOrder(clients, key, reply, ++event_sequence, static_cast<std::uint16_t>(*rejection));
    } else if (const auto* limit = std::get_if<rialto::AcceptedLimitOrder>(&reply.result)) {
        sendLimitResult(clients, key, reply, *limit, event_sequence);
    } else if (const auto* market = std::get_if<rialto::AcceptedMarketOrder>(&reply.result)) {
        sendMarketResult(clients, key, reply, *market, event_sequence);
    } else {
        const auto& cancel = std::get<rialto::AcceptedCancelOrder>(reply.result);
        sendCancelled(clients, key, cancel.cancelled_quantity, user_cancel_reason, reply.command_sequence,
                      event_sequence);
        publishLevelUpdate(clients, cancel.level_update, event_sequence);
    }
}

enum class ReceiveStatus { Finished, QueueFull };

template <typename CommandQueue>
ReceiveStatus receiveRequests(Clients& clients, CommandQueue& commands,
                              rialto::ClientId client_id, std::uint64_t& command_sequence) {
    std::array<std::uint8_t, 256> incoming;
    bool read_once = false;
    while (true) {
        const auto client = clients.by_id.find(client_id);
        if (client == clients.by_id.end() || client->second.read_closed) {
            return ReceiveStatus::Finished;
        }

        auto& connection = client->second;
        auto& buffer = connection.buffer;
        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid request header.\n";
            clients.by_id.erase(client);
            return ReceiveStatus::Finished;
        }
        if (frame.status == rialto::net::FrameStatus::Ready) {
            const auto request = rialto::net::decodeRequest(buffer.bytes().first(frame.frame_size));
            if (!request) {
                std::cerr << "Invalid client request.\n";
                clients.by_id.erase(client);
                return ReceiveStatus::Finished;
            }
            const rialto::EngineCommand command{
                .client_id = client_id,
                .command_sequence = command_sequence + 1,
                .payload = toCommandPayload(*request),
            };
            if (!commands.tryPush(command)) {
                if (!connection.read_paused) {
                    connection.read_paused = true;
                    if (!watchClient(clients, EPOLL_CTL_MOD, client_id, connection)) {
                        clients.by_id.erase(client);
                        return ReceiveStatus::Finished;
                    }
                }
                clients.paused_readers.push_back(client_id);
                return ReceiveStatus::QueueFull;
            }

            ++command_sequence;
            ++connection.commands_in_flight;
            buffer.consume(frame.frame_size);
            logRequest(*request);
            continue;
        }

        // One read per readiness event gives other connections a turn.
        if (read_once) {
            return ReceiveStatus::Finished;
        }
        const auto received = ::recv(connection.socket.get(), incoming.data(), incoming.size(), MSG_DONTWAIT);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return ReceiveStatus::Finished;
            }
            std::perror("recv");
            clients.by_id.erase(client);
            return ReceiveStatus::Finished;
        }
        if (received == 0) {
            if (!buffer.bytes().empty()) {
                std::cerr << "Client closed before sending a complete request.\n";
                clients.by_id.erase(client);
                return ReceiveStatus::Finished;
            }
            connection.read_closed = true;
            refreshClientWatch(clients, client_id);
            return ReceiveStatus::Finished;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            clients.by_id.erase(client);
            return ReceiveStatus::Finished;
        }
        read_once = true;
    }
}

template <typename CommandQueue>
void resumePausedReaders(Clients& clients, CommandQueue& commands,
                         std::uint64_t& command_sequence) {
    while (!clients.paused_readers.empty()) {
        const auto client_id = clients.paused_readers.front();
        clients.paused_readers.pop_front();
        if (receiveRequests(clients, commands, client_id, command_sequence) == ReceiveStatus::QueueFull) {
            return;
        }

        const auto client = clients.by_id.find(client_id);
        if (client != clients.by_id.end() && !client->second.read_closed) {
            client->second.read_paused = false;
            refreshClientWatch(clients, client_id);
        }
    }
}

void drainEngineReplies(Clients& clients, rialto::BoundedQueue<rialto::EngineReply>& replies,
                        std::uint64_t& event_sequence) {
    while (const auto reply = replies.tryPop()) {
        clients.resting_order_count = reply->resting_order_count;
        clients.completed_command_sequence = reply->command_sequence;
        sendEngineReply(clients, *reply, event_sequence);

        const auto client_id = reply->client_id;
        const auto client = clients.by_id.find(client_id);
        if (client != clients.by_id.end()) {
            auto& connection = client->second;
            --connection.commands_in_flight;
            if (connection.read_closed && connection.commands_in_flight == 0 && connection.replies.bytes().empty()) {
                refreshClientWatch(clients, client_id);
            }
        }
    }
}

void stopClientReads(Clients& clients) {
    clients.shutting_down = true;
    clients.paused_readers.clear();
    for (auto client = clients.by_id.begin(); client != clients.by_id.end();) {
        if (watchClient(clients, EPOLL_CTL_MOD, client->first, client->second)) {
            ++client;
        } else {
            client = clients.by_id.erase(client);
        }
    }
}

template <typename CommandQueue>
int runGateway(rialto::SocketFd listener, int epoll_fd, int reply_event_fd, int shutdown_fd, CommandQueue& commands,
               rialto::BoundedQueue<rialto::EngineReply>& replies,
               const std::atomic<rialto::EngineWorkerStatus>& worker_status, bool tcp_nodelay) {
    Clients clients{epoll_fd, {}, {}};
    rialto::ClientId next_client_id = 1;
    std::uint64_t command_sequence = 0;
    std::uint64_t event_sequence = 0;
    bool worker_failed = false;
    std::optional<std::chrono::steady_clock::time_point> flush_deadline;
    const auto begin_shutdown = [&] {
        listener = rialto::SocketFd(-1);
        commands.close();
        stopClientReads(clients);
    };
    while (true) {
        int timeout_ms = -1;
        if (clients.shutting_down && (worker_failed || clients.completed_command_sequence == command_sequence)) {
            const bool pending_writes = std::ranges::any_of(clients.by_id, [](const auto& client) {
                return !client.second.replies.bytes().empty();
            });
            if (!pending_writes) {
                return worker_failed ? 1 : 0;
            }

            const auto now = std::chrono::steady_clock::now();
            if (!flush_deadline) {
                flush_deadline = now + shutdown_flush_timeout;
            }
            if (now >= *flush_deadline) {
                std::cerr << "Timed out flushing client replies during shutdown.\n";
                return 1;
            }
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*flush_deadline - now);
            timeout_ms = static_cast<int>(remaining.count());
        }

        epoll_event ready_event{};
        const int ready_count = ::epoll_wait(epoll_fd, &ready_event, 1, timeout_ms);
        if (ready_count == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("epoll_wait");
            return 1;
        }
        if (ready_count == 0) {
            continue;
        }
        if (ready_event.data.u64 == shutdown_event_id) {
            signalfd_siginfo signal_info{};
            ssize_t received;
            do {
                received = ::read(shutdown_fd, &signal_info, sizeof(signal_info));
            } while (received == -1 && errno == EINTR);
            if (received == -1 && errno == EAGAIN) {
                continue;
            }
            if (received != static_cast<ssize_t>(sizeof(signal_info))) {
                std::cerr << "Could not read a shutdown signal from signalfd.\n";
                return 1;
            }
            if (!clients.shutting_down) {
                begin_shutdown();
            }
            continue;
        }
        if (ready_event.data.u64 == reply_event_id) {
            if (!rialto::net::readEventFd(reply_event_fd) && errno != EAGAIN) {
                std::perror("eventfd_read");
                return 1;
            }
            worker_failed = worker_status.load(std::memory_order_acquire) != rialto::EngineWorkerStatus::Completed;
            if (worker_failed && !clients.shutting_down) {
                begin_shutdown();
            }
            drainEngineReplies(clients, replies, event_sequence);
            if (!clients.shutting_down) {
                resumePausedReaders(clients, commands, command_sequence);
            }
            continue;
        }
        if (ready_event.data.u64 != listener_id) {
            const auto client_id = ready_event.data.u64;
            if ((ready_event.events & (EPOLLERR | EPOLLHUP)) != 0) {
                clients.by_id.erase(client_id);
                continue;
            }
            if (!clients.shutting_down && (ready_event.events & (EPOLLIN | EPOLLRDHUP)) != 0) {
                receiveRequests(clients, commands, client_id, command_sequence);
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
        const int nodelay = tcp_nodelay ? 1 : 0;
        if (::setsockopt(socket.get(), IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay)) == -1) {
            std::perror("setsockopt TCP_NODELAY");
            continue;
        }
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

} // namespace

int main(int argc, char* argv[]) {
    constexpr std::string_view usage = "Usage: rialto_server [--journal <path>] [--max-resting-orders <count>] "
                                       "[--min-price <ticks>] [--max-price <ticks>] [--spsc-commands] "
                                       "[--tcp-nodelay|--no-tcp-nodelay]\n";
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    const char* journal_path = nullptr;
    std::optional<std::size_t> resting_order_limit;
    std::optional<rialto::Price> min_price;
    std::optional<rialto::Price> max_price;
    bool use_spsc_commands = false;
    std::optional<bool> tcp_nodelay;
    for (int index = 1; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--spsc-commands" && !use_spsc_commands) {
            use_spsc_commands = true;
            continue;
        }
        if ((option == "--tcp-nodelay" || option == "--no-tcp-nodelay") && !tcp_nodelay.has_value()) {
            tcp_nodelay = option == "--tcp-nodelay";
            continue;
        }
        if (++index == argc) {
            std::cerr << usage;
            return 1;
        }
        const std::string_view value = argv[index];
        if (option == "--journal" && !journal_path && !value.empty()) {
            journal_path = argv[index];
        } else if (option == "--max-resting-orders" && !resting_order_limit) {
            std::size_t limit = 0;
            const auto* end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, limit);
            if (parsed.ec != std::errc{} || parsed.ptr != end) {
                std::cerr << "--max-resting-orders requires a nonnegative integer that fits in size_t.\n";
                return 1;
            }
            resting_order_limit = limit;
        } else if ((option == "--min-price" && !min_price) || (option == "--max-price" && !max_price)) {
            rialto::Price price = 0;
            const auto* end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, price);
            if (parsed.ec != std::errc{} || parsed.ptr != end || price <= 0) {
                std::cerr << option << " requires a positive integer price in ticks.\n";
                return 1;
            }
            auto& bound = option == "--min-price" ? min_price : max_price;
            bound = price;
        } else {
            std::cerr << usage;
            return 1;
        }
    }
    constexpr rialto::PriceBounds default_bounds;
    const auto minimum = min_price.value_or(default_bounds.minimum());
    const auto maximum = max_price.value_or(default_bounds.maximum());
    if (!rialto::PriceBounds::valid(minimum, maximum)) {
        std::cerr << "--min-price must be less than or equal to --max-price.\n";
        return 1;
    }
    const rialto::PriceBounds price_bounds{minimum, maximum};

    sigset_t shutdown_signals;
    if (::sigemptyset(&shutdown_signals) == -1 || ::sigaddset(&shutdown_signals, SIGINT) == -1) {
        std::perror("sigset");
        return 1;
    }
    // The worker inherits this mask, so SIGINT is handled by the gateway's signalfd.
    const int mask_error = ::pthread_sigmask(SIG_BLOCK, &shutdown_signals, nullptr);
    if (mask_error != 0) {
        std::cerr << "pthread_sigmask: " << std::strerror(mask_error) << '\n';
        return 1;
    }
    const rialto::SocketFd shutdown_event(::signalfd(-1, &shutdown_signals, SFD_NONBLOCK | SFD_CLOEXEC));
    if (shutdown_event.get() == -1) {
        std::perror("signalfd");
        return 1;
    }

    rialto::SocketFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0));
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

    std::optional<rialto::journal::JournalWriter> journal_writer;
    if (journal_path) {
        journal_writer = rialto::journal::JournalWriter::create(journal_path, resting_order_limit, price_bounds);
        if (!journal_writer) {
            std::cerr << "Could not create journal " << journal_path << ".\n";
            return 1;
        }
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

    const rialto::SocketFd reply_event(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
    if (reply_event.get() == -1) {
        std::perror("eventfd");
        return 1;
    }
    if (!watchReadable(epoll_fd.get(), listener.get(), listener_id) ||
        !watchReadable(epoll_fd.get(), reply_event.get(), reply_event_id) ||
        !watchReadable(epoll_fd.get(), shutdown_event.get(), shutdown_event_id)) {
        return 1;
    }

    const auto serve = [&](auto& commands) {
        rialto::BoundedQueue<rialto::EngineReply> replies(reply_queue_capacity);
        std::atomic worker_status{rialto::EngineWorkerStatus::Completed};
        std::thread worker([&commands, &replies, &reply_event, &worker_status,
                            writer = std::move(journal_writer), resting_order_limit, price_bounds]() mutable {
            const auto notify_gateway = [&reply_event] {
                if (!rialto::net::signalEventFd(reply_event.get())) {
                    std::perror("eventfd_write");
                    return false;
                }
                return true;
            };
            const auto status = rialto::runEngineWorker(commands, replies, notify_gateway, std::move(writer),
                                                        resting_order_limit, price_bounds);
            if (status != rialto::EngineWorkerStatus::Completed) {
                worker_status.store(status, std::memory_order_release);
                notify_gateway();
            }
        });

        std::cout << "Listening on 127.0.0.1:" << port << std::endl;
        const int status = runGateway(std::move(listener), epoll_fd.get(), reply_event.get(), shutdown_event.get(),
                                      commands, replies, worker_status, tcp_nodelay.value_or(true));
        commands.close();
        // Keep making room for replies until the worker has drained accepted commands.
        while (replies.waitPop()) {
        }
        worker.join();
        const auto result = worker_status.load(std::memory_order_relaxed);
        if (result == rialto::EngineWorkerStatus::CappedBookAllocationFailed) {
            std::cerr << "Could not allocate the configured capped order book.\n";
        } else if (result == rialto::EngineWorkerStatus::JournalAppendFailed) {
            std::cerr << "Could not append a command to journal " << journal_path << ".\n";
        } else if (result == rialto::EngineWorkerStatus::JournalCloseFailed) {
            std::cerr << "Could not flush and close journal " << journal_path << ".\n";
        }
        return result == rialto::EngineWorkerStatus::Completed ? status : 1;
    };

    if (use_spsc_commands) {
        rialto::SpscQueue<rialto::EngineCommand> commands(command_queue_capacity);
        return serve(commands);
    }
    rialto::BoundedQueue<rialto::EngineCommand> commands(command_queue_capacity);
    return serve(commands);
}
