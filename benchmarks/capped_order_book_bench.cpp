#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <optional>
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

std::optional<double> run(std::span<const Cycle> workload) {
    rialto::Engine engine{capacity};
    for (rialto::OrderId id = 1; id <= capacity; ++id) {
        if (!placeBuy(engine, {id, 0, price_ticks, quantity})) {
            return std::nullopt;
        }
    }

    const auto start = std::chrono::steady_clock::now();
    for (const auto& cycle : workload) {
        const auto result = engine.processCancelOrder(cycle.cancel);
        const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&result);
        if (!cancelled || cancelled->cancelled_quantity != quantity || !placeBuy(engine, cycle.buy)) {
            return std::nullopt;
        }
    }
    const auto finish = std::chrono::steady_clock::now();

    const rialto::BookSnapshot expected_book{{{price_ticks, capacity * quantity}}, {}};
    if (engine.restingOrderCount() != capacity || engine.snapshot(2) != expected_book) {
        return std::nullopt;
    }
    return std::chrono::duration<double>(finish - start).count();
}

} // namespace

int main() {
    const auto workload = makeWorkload();
    if (!run(std::span{workload}.first(warmup_cycles))) {
        std::cerr << "Warm-up failed to complete all cycles and leave a full book.\n";
        return 1;
    }
    const auto seconds = run(workload);
    if (!seconds || *seconds <= 0.0) {
        std::cerr << "Timed run failed to complete all cycles and leave a full book.\n";
        return 1;
    }

    std::cout << "Capacity: " << capacity << '\n'
              << "Warm-up cycles: " << warmup_cycles << '\n'
              << "Measured cycles: " << workload.size() << '\n'
              << std::fixed << std::setprecision(6)
              << "Elapsed seconds: " << *seconds << '\n'
              << std::setprecision(0)
              << "Cycles per second: " << static_cast<double>(workload.size()) / *seconds << '\n';
    return 0;
}
