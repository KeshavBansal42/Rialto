#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <thread>
#include <variant>

#include <sys/epoll.h>
#include <sys/eventfd.h>

#include "rialto/engine_worker.hpp"
#include "rialto/net/event_fd.hpp"
#include "socket_fd.hpp"

int main() {
    const rialto::SocketFd reply_event(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
    if (reply_event.get() == -1) {
        std::perror("eventfd");
        return 1;
    }

    const rialto::SocketFd epoll_fd(::epoll_create1(EPOLL_CLOEXEC));
    if (epoll_fd.get() == -1) {
        std::perror("epoll_create1");
        return 1;
    }

    epoll_event reply_watch{};
    reply_watch.events = EPOLLIN;
    reply_watch.data.fd = reply_event.get();
    if (::epoll_ctl(epoll_fd.get(), EPOLL_CTL_ADD, reply_event.get(), &reply_watch) == -1) {
        std::perror("epoll_ctl");
        return 1;
    }

    rialto::BoundedQueue<rialto::EngineCommand> commands(1);
    rialto::BoundedQueue<rialto::EngineReply> replies(1);
    constexpr rialto::OrderKey key{7, 1};
    constexpr std::uint64_t command_sequence = 42;

    std::thread worker([&commands, &replies, &reply_event] {
        rialto::runEngineWorker(commands, replies, [&reply_event] {
            return rialto::net::signalEventFd(reply_event.get());
        });
    });
    const bool submitted = commands.tryPush(rialto::EngineCommand{
        .client_id = key.client_id,
        .command_sequence = command_sequence,
        .payload = rialto::NewLimitFields{key.order_id, 0, 100, 10},
    });
    commands.close();

    epoll_event ready{};
    constexpr int timeout_ms = 1000;
    int ready_count;
    do {
        ready_count = ::epoll_wait(epoll_fd.get(), &ready, 1, timeout_ms);
    } while (ready_count == -1 && errno == EINTR);

    const auto notifications = rialto::net::readEventFd(reply_event.get());
    const auto reply = replies.tryPop();
    worker.join();

    if (!submitted || ready_count != 1 || ready.data.fd != reply_event.get() ||
        (ready.events & EPOLLIN) == 0) {
        std::cerr << "Expected epoll_wait to report the reply eventfd before the timeout.\n";
        return 1;
    }
    if (notifications != 1 || !reply || reply->key != key || reply->command_sequence != command_sequence) {
        std::cerr << "Expected one notification and a queued reply for the submitted command.\n";
        return 1;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&reply->result);
    if (!accepted || !accepted->trades.empty() || !accepted->resting ||
        accepted->resting->price != 100 || accepted->resting->quantity != 10) {
        std::cerr << "Expected the notified reply to rest 10 units at 100.\n";
        return 1;
    }
    return 0;
}
