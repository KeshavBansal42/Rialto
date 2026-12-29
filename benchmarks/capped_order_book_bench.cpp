#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <optional>
#include <ratio>
#include <span>
#include <variant>
#include <vector>

#include "rialto/engine.hpp"
#include "rialto/types.hpp"

namespace {

constexpr std::size_t capacity = 1'024;
constexpr std::size_t warmup_cycles = 100'000;
constexpr std::size_t measured_cycles = 1'000'000;
constexpr rialto::ClientId client_id = 1;
constexpr rialto::Price price_ticks = 100;
constexpr rialto::Quantity quantity = 10;

struct Cycle {
    rialto::OrderKey cancel;
    rialto::NewLimitFields buy;
};

struct Timings {
    std::chrono::duration<double> setup;
    std::chrono::duration<double> initial_fill;
    std::chrono::duration<double> cycles;
};

std::vector<Cycle> makeWorkload() {
    std::vector<Cycle> workload;
    workload.reserve(measured_cycles);
    for (rialto::OrderId id = 1; id <= measured_cycles; ++id) {
        workload.push_back({{client_id, id}, {id + capacity, 0, price_ticks, quantity}});
    }
    return workload;
}

bool placeBuy(rialto::Engine& engine, const rialto::NewLimitFields& buy) {
    const auto result = engine.processLimitOrder(client_id, buy);
    const auto* accepted = std::get_if<rialto::AcceptedLimitOrder>(&result);
    return accepted && accepted->resting && accepted->resting->quantity == quantity;
}

std::optional<Timings> run(std::span<const Cycle> workload) {
    using Clock = std::chrono::steady_clock;
    const auto setup_start = Clock::now();
    rialto::Engine engine{capacity};
    const auto fill_start = Clock::now();
    for (rialto::OrderId id = 1; id <= capacity; ++id) {
        if (!placeBuy(engine, {id, 0, price_ticks, quantity})) {
            return std::nullopt;
        }
    }

    const auto cycles_start = Clock::now();
    for (const auto& cycle : workload) {
        const auto result = engine.processCancelOrder(cycle.cancel);
        const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&result);
        if (!cancelled || cancelled->cancelled_quantity != quantity || !placeBuy(engine, cycle.buy)) {
            return std::nullopt;
        }
    }
    const auto finish = Clock::now();

    const rialto::BookSnapshot expected_book{{{price_ticks, capacity * quantity}}, {}};
    if (engine.restingOrderCount() != capacity || engine.snapshot(2) != expected_book) {
        return std::nullopt;
    }
    return Timings{fill_start - setup_start, cycles_start - fill_start, finish - cycles_start};
}

} // namespace

int main() {
    const auto workload = makeWorkload();
    if (!run(std::span{workload}.first(warmup_cycles))) {
        std::cerr << "Warm-up failed to complete all cycles and leave a full book.\n";
        return 1;
    }
    const auto timings = run(workload);
    if (!timings || timings->cycles.count() <= 0.0) {
        std::cerr << "Timed run failed to complete all cycles and leave a full book.\n";
        return 1;
    }

    using Microseconds = std::chrono::duration<double, std::micro>;
    std::cout << "Capacity: " << capacity << '\n'
              << "Warm-up cycles: " << warmup_cycles << '\n'
              << "Measured cycles: " << workload.size() << '\n'
              << std::fixed << std::setprecision(3)
              << "Book setup microseconds: " << Microseconds(timings->setup).count() << '\n'
              << "Initial fill microseconds: " << Microseconds(timings->initial_fill).count() << '\n'
              << "Setup and initial fill microseconds: " << Microseconds(timings->setup + timings->initial_fill).count()
              << '\n'
              << std::setprecision(6)
              << "Elapsed seconds: " << timings->cycles.count() << '\n'
              << std::setprecision(0)
              << "Cycles per second: " << static_cast<double>(workload.size()) / timings->cycles.count() << '\n';
    return 0;
}
