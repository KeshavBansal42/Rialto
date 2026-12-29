#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <stdexcept>

namespace rialto {

class FixedRateSchedule {
public:
    using Clock = std::chrono::steady_clock;

    FixedRateSchedule(Clock::time_point start, Clock::duration interval)
        : next_deadline_(start), interval_(interval) {
        if (interval <= Clock::duration::zero()) {
            throw std::invalid_argument("The send interval must be positive.");
        }
    }

    [[nodiscard]] std::optional<Clock::time_point> nextDeadline() const noexcept {
        return next_deadline_;
    }

    // Return the scheduled time of the due send, so callers can measure lateness.
    [[nodiscard]] std::optional<Clock::time_point> takeDue(Clock::time_point now) noexcept {
        if (!next_deadline_ || now < *next_deadline_) {
            return std::nullopt;
        }

        const auto due = *next_deadline_;
        // A late send leaves the rest of the schedule anchored to its original start.
        if (due > Clock::time_point::max() - interval_) {
            next_deadline_.reset();
        } else {
            next_deadline_ = due + interval_;
        }
        return due;
    }

private:
    std::optional<Clock::time_point> next_deadline_;
    const Clock::duration interval_;
};

[[nodiscard]] inline std::chrono::microseconds elapsedSinceDeadline(
    FixedRateSchedule::Clock::time_point deadline, FixedRateSchedule::Clock::time_point observed_at) noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(observed_at - deadline);
}

[[nodiscard]] inline std::optional<double> buysPerSecond(
    std::size_t count, FixedRateSchedule::Clock::duration elapsed) noexcept {
    if (elapsed <= FixedRateSchedule::Clock::duration::zero()) {
        return std::nullopt;
    }
    return static_cast<double>(count) / std::chrono::duration<double>(elapsed).count();
}

} // namespace rialto
