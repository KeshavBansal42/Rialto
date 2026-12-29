#include "fixed_rate_client.hpp"
#include "fixed_rate_schedule.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <iostream>
#include <optional>
#include <span>

#include <poll.h>
#include <sys/socket.h>
#include <time.h>

#include "rialto/net/codec.hpp"

namespace rialto {
namespace {

using namespace net;
using Clock = FixedRateSchedule::Clock;

constexpr std::uint32_t quantity = 10;
constexpr std::uint64_t price_ticks = 100;

struct BuyReplies {
    std::uint64_t completed = 0;
    std::optional<AcceptedFields> accepted;

    bool drain(ReceiveBuffer& buffer, std::uint64_t sent) {
        for (auto frame = peekFrame(buffer.bytes()); frame.status != FrameStatus::NeedMore;
             frame = peekFrame(buffer.bytes())) {
            if (frame.status == FrameStatus::InvalidHeader || completed == sent) {
                return false;
            }
            const auto bytes = buffer.bytes().first(frame.frame_size);
            if (!accepted) {
                accepted = decodeAccepted(bytes);
                if (!accepted || accepted->order_id != completed + 1) {
                    return false;
                }
            } else {
                const auto rested = decodeRested(bytes);
                if (!rested || rested->order_id != accepted->order_id || rested->remaining != quantity ||
                    rested->command_sequence != accepted->command_sequence ||
                    rested->event_sequence <= accepted->event_sequence) {
                    return false;
                }
                accepted.reset();
                ++completed;
            }
            buffer.consume(frame.frame_size);
        }
        return true;
    }
};

timespec timeUntil(Clock::time_point deadline) {
    using namespace std::chrono;
    const auto now = Clock::now();
    if (deadline <= now) {
        return {};
    }
    const auto remaining = deadline - now;
    const auto seconds = duration_cast<std::chrono::seconds>(remaining);
    const auto nanos = duration_cast<nanoseconds>(remaining - seconds);
    return {static_cast<time_t>(seconds.count()), static_cast<long>(nanos.count())};
}

} // namespace

int runFixedRateClient(int socket_fd, net::ReceiveBuffer& buffer,
                       std::chrono::microseconds interval, std::uint32_t order_count) {
    FixedRateSchedule schedule{Clock::now(), interval};
    BuyReplies replies;
    std::uint64_t sent = 0;
    std::array<std::uint8_t, net::detail::new_limit_frame_size> outgoing;
    std::span<const std::uint8_t> pending;
    std::array<std::uint8_t, net::detail::max_frame_size> incoming;

    while (true) {
        if (!replies.drain(buffer, sent)) {
            std::cerr << "Expected ACCEPTED and RESTED in order for every fixed-rate buy.\n";
            return 1;
        }
        if (replies.completed == order_count) {
            std::cout << "Fixed-rate buys completed: " << replies.completed << '\n';
            return 0;
        }

        std::optional<timespec> timeout;
        if (pending.empty() && sent < order_count) {
            if (const auto deadline = schedule.nextDeadline()) {
                if (schedule.takeDue(Clock::now())) {
                    outgoing = encodeNewLimit(sent + 1, 0, price_ticks, quantity);
                    pending = outgoing;
                } else {
                    timeout = timeUntil(*deadline);
                }
            } else {
                std::cerr << "Fixed-rate send schedule exhausted the clock range.\n";
                return 1;
            }
        }

        pollfd watched{socket_fd, static_cast<short>(POLLIN | (pending.empty() ? 0 : POLLOUT)), 0};
        const auto ready = ::ppoll(&watched, 1, timeout ? &*timeout : nullptr, nullptr);
        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("ppoll");
            return 1;
        }
        if (watched.revents & POLLOUT) {
            const auto written = ::send(socket_fd, pending.data(), pending.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
            if (written > 0) {
                pending = pending.subspan(static_cast<std::size_t>(written));
                if (pending.empty()) {
                    ++sent;
                }
            } else if (written == 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
                std::cerr << "Could not send a fixed-rate buy.\n";
                return 1;
            }
        }
        if (watched.revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
            const auto received = ::recv(socket_fd, incoming.data(), incoming.size(), MSG_DONTWAIT);
            if (received == -1) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }
                std::perror("recv");
                return 1;
            }
            if (received == 0) {
                std::cerr << "Server closed before all fixed-rate replies arrived.\n";
                return 1;
            }
            if (!buffer.append(std::span{incoming}.first(static_cast<std::size_t>(received)))) {
                std::cerr << "Fixed-rate receive buffer is full.\n";
                return 1;
            }
        }
    }
}

} // namespace rialto
