#include <chrono>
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
    if (rialto::elapsedSinceDeadline(*late_deadline, sent_at) != 70us) {
        std::cerr << "Expected 70 us of send lateness for an order due at 100 us and sent at 170 us.\n";
        return 1;
    }
    if (rialto::elapsedSinceDeadline(*late_deadline, start + 230us) != 130us) {
        std::cerr << "Expected the 130 us sample to include the 70 us send delay.\n";
        return 1;
    }
    if (schedule.takeDue(start + 200us) != start + 200us || schedule.nextDeadline() != start + 300us ||
        schedule.takeDue(start + 300us) != start + 300us) {
        std::cerr << "Expected the next two sends at 200 us and 300 us.\n";
        return 1;
    }
    return 0;
}
