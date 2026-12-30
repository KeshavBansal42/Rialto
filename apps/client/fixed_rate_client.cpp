#include "fixed_rate_client.hpp"
#include "fixed_rate_schedule.hpp"
#include "round_trip_stats.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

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

struct BuyTiming {
    Clock::time_point deadline;
    Clock::time_point sent_at{};
};

struct BuyReplies {
    std::optional<AcceptedFields> accepted;
    std::vector<BuyTiming> timings;
    std::vector<std::chrono::microseconds> scheduled_to_rested;
    std::vector<std::chrono::microseconds> send_to_rested;

    bool drain(ReceiveBuffer& buffer, std::uint64_t sent, Clock::time_point received_at) {
        for (auto frame = peekFrame(buffer.bytes()); frame.status != FrameStatus::NeedMore;
             frame = peekFrame(buffer.bytes())) {
            const auto completed = scheduled_to_rested.size();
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
                const auto& timing = timings[completed];
                scheduled_to_rested.push_back(elapsedMicroseconds(timing.deadline, received_at));
                send_to_rested.push_back(elapsedMicroseconds(timing.sent_at, received_at));
                accepted.reset();
            }
            buffer.consume(frame.frame_size);
        }
        return true;
    }
};

void printTimingSummary(std::string_view label, std::span<std::chrono::microseconds> samples) {
    const auto summary = sortAndSummarizeRoundTrips(samples);
    std::cout << label << " summary: samples=" << samples.size()
              << " p50=" << std::fixed << std::setprecision(1) << summary.p50_us
              << " us p95=" << summary.p95.count() << " us\n";
}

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
    BuyReplies replies;
    std::vector<std::chrono::microseconds> send_lateness;
    try {
        replies.timings.reserve(order_count);
        replies.scheduled_to_rested.reserve(order_count);
        replies.send_to_rested.reserve(order_count);
        send_lateness.reserve(order_count);
    } catch (const std::bad_alloc&) {
        std::cerr << "Could not allocate timing storage for fixed-rate buys.\n";
        return 1;
    } catch (const std::length_error&) {
        std::cerr << "Fixed-rate order count exceeds timing storage capacity.\n";
        return 1;
    }
    auto received_at = Clock::now();
    FixedRateSchedule schedule{received_at, interval};
    std::uint64_t sent = 0;
    std::array<std::uint8_t, net::detail::new_limit_frame_size> outgoing;
    std::span<const std::uint8_t> pending;
    std::array<std::uint8_t, net::detail::max_frame_size> incoming;

    while (true) {
        if (!replies.drain(buffer, sent, received_at)) {
            std::cerr << "Expected ACCEPTED and RESTED in order for every fixed-rate buy.\n";
            return 1;
        }
        if (replies.scheduled_to_rested.size() == order_count) {
            const auto offered = buysPerSecond(1, interval);
            const auto achieved = buysPerSecond(order_count, received_at - replies.timings.front().deadline);
            if (!offered || !achieved) {
                std::cerr << "Expected a positive measurement window for fixed-rate buys.\n";
                return 1;
            }
            std::cout << "Fixed-rate buys completed: " << order_count << '\n';
            printTimingSummary("Scheduled-to-RESTED", replies.scheduled_to_rested);
            printTimingSummary("Send lateness", send_lateness);
            printTimingSummary("Send-to-RESTED", replies.send_to_rested);
            std::cout << "Fixed-rate rates: offered=" << *offered << " buys/s achieved=" << *achieved << " buys/s\n";
            return 0;
        }

        std::optional<timespec> timeout;
        if (pending.empty() && sent < order_count) {
            if (const auto deadline = schedule.nextDeadline()) {
                if (const auto due = schedule.takeDue(Clock::now())) {
                    replies.timings.push_back({.deadline = *due});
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
                    auto& timing = replies.timings.back();
                    timing.sent_at = Clock::now();
                    send_lateness.push_back(elapsedMicroseconds(timing.deadline, timing.sent_at));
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
            received_at = Clock::now();
            if (!buffer.append(std::span{incoming}.first(static_cast<std::size_t>(received)))) {
                std::cerr << "Fixed-rate receive buffer is full.\n";
                return 1;
            }
        }
    }
}

} // namespace rialto
