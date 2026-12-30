#include <chrono>
#include <cmath>
#include <iostream>

#include "fixed_rate_schedule.hpp"

int main() {
    using namespace std::chrono_literals;
    using Clock = rialto::FixedRateSchedule::Clock;
    const Clock::time_point start{1s};
    rialto::FixedRateSchedule schedule{start, 100us};

    if (schedule.nextDeadline() != start || schedule.takeDue(start) != start ||
        schedule.nextDeadline() != start + 100us || schedule.takeDue(start + 99us)) {
        std::cerr << "Expected the first send at the start and the second to be due at 100 us.\n";
        return 1;
    }
    const auto sent_at = start + 170us;
    const auto late_deadline = schedule.takeDue(sent_at);
    if (late_deadline != start + 100us || schedule.nextDeadline() != start + 200us ||
        schedule.takeDue(start + 199us)) {
        std::cerr << "Expected a send at 170 us to keep its 100 us deadline and the next deadline at 200 us.\n";
        return 1;
    }
    if (rialto::elapsedMicroseconds(*late_deadline, sent_at) != 70us) {
        std::cerr << "Expected 70 us of send lateness for an order due at 100 us and sent at 170 us.\n";
        return 1;
    }
    const auto rested_at = start + 230us;
    if (rialto::elapsedMicroseconds(sent_at, rested_at) != 60us ||
        rialto::elapsedMicroseconds(*late_deadline, rested_at) != 130us) {
        std::cerr << "Expected 60 us from send to RESTED and 130 us from the scheduled time.\n";
        return 1;
    }
    if (schedule.takeDue(start + 200us) != start + 200us || schedule.nextDeadline() != start + 300us ||
        schedule.takeDue(start + 300us) != start + 300us) {
        std::cerr << "Expected the next two sends at 200 us and 300 us.\n";
        return 1;
    }
    const auto offered = rialto::buysPerSecond(1, 100us);
    const auto last_rested = start + 2ms;
    const auto achieved = rialto::buysPerSecond(10, last_rested - start);
    if (!offered || !achieved || std::abs(*offered - 10'000.0) > 0.001 ||
        std::abs(*achieved - 5'000.0) > 0.001) {
        std::cerr << "Expected 10,000 offered buys/s and 5,000 achieved buys/s.\n";
        return 1;
    }
    return 0;
}
