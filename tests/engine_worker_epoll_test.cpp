#include <cerrno>
#include <chrono>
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

namespace {

using namespace std::chrono_literals;

constexpr rialto::ClientId client_id = 7;
constexpr std::uint64_t first_sequence = 42;

rialto::EngineCommand buyCommand(rialto::OrderId order_id) {
    return {
        .client_id = client_id,
        .command_sequence = first_sequence + order_id - 1,
        .payload = rialto::NewLimitFields{order_id, 0, 100, 10},
    };
}

bool expectOneNotification(int epoll_fd, int reply_event_fd) {
    epoll_event ready{};
    int ready_count;
    do {
        ready_count = ::epoll_wait(epoll_fd, &ready, 1, 1000);
    } while (ready_count == -1 && errno == EINTR);

    return ready_count == 1 && ready.data.fd == reply_event_fd && (ready.events & EPOLLIN) != 0 &&
           rialto::net::readEventFd(reply_event_fd) == 1;
}

bool expectRestedReply(rialto::BoundedQueue<rialto::EngineReply>& replies, rialto::OrderId order_id) {
    const auto reply = replies.tryPop();
    if (!reply || reply->client_id != client_id || reply->order_id != order_id ||
        reply->command_sequence != first_sequence + order_id - 1) {
        return false;
    }

    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&reply->result);
    return accepted && accepted->trades.empty() && accepted->resting &&
           accepted->resting->price == 100 && accepted->resting->quantity == 10;
}

bool verifyReplyNotifications(int epoll_fd, int reply_event_fd,
                              rialto::BoundedQueue<rialto::EngineCommand>& commands,
                              rialto::BoundedQueue<rialto::EngineReply>& replies) {
    const auto deadline = std::chrono::steady_clock::now() + 1s;
    while (replies.size() < 2 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
    }

    if (replies.size() != 2 || !expectOneNotification(epoll_fd, reply_event_fd)) {
        std::cerr << "Expected two queued replies to share one eventfd notification.\n";
        return false;
    }
    if (!expectRestedReply(replies, 1) || !expectRestedReply(replies, 2) || replies.size() != 0) {
        std::cerr << "Expected to drain both rested replies in order.\n";
        return false;
    }
    if (!commands.tryPush(buyCommand(3)) || !expectOneNotification(epoll_fd, reply_event_fd) ||
        !expectRestedReply(replies, 3)) {
        std::cerr << "Expected the third reply to signal eventfd after the queue was drained.\n";
        return false;
    }
    return true;
}

} // namespace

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

    rialto::BoundedQueue<rialto::EngineCommand> commands(2);
    rialto::BoundedQueue<rialto::EngineReply> replies(2);
    if (!commands.tryPush(buyCommand(1)) || !commands.tryPush(buyCommand(2))) {
        std::cerr << "Expected both initial commands to fit in the queue.\n";
        return 1;
    }

    std::thread worker([&commands, &replies, &reply_event] {
        rialto::runEngineWorker(commands, replies, [&reply_event] {
            return rialto::net::signalEventFd(reply_event.get());
        });
    });
    const bool passed = verifyReplyNotifications(epoll_fd.get(), reply_event.get(), commands, replies);
    commands.close();
    if (!passed) {
        replies.close();
    }
    worker.join();
    if (!passed) {
        return 1;
    }
    if (rialto::net::readEventFd(reply_event.get()) || replies.tryPop()) {
        std::cerr << "Expected no additional notifications or replies after the worker finished.\n";
        return 1;
    }
    return 0;
}
