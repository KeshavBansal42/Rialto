#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <vector>

#include "rialto/book.hpp"
#include "rialto/types.hpp"

namespace {

constexpr std::size_t pair_count = 10'000;
constexpr std::size_t submission_count = 2 * pair_count;

struct OrderPair {
    rialto::LimitOrder sell;
    rialto::MarketOrder buy;
};

struct Counts {
    std::size_t accepted_orders = 0;
    std::size_t fills = 0;
};

std::vector<OrderPair> makeWorkload() {
    std::vector<OrderPair> workload;
    workload.reserve(pair_count);
    for (std::size_t index = 0; index < pair_count; ++index) {
        const auto order_id = static_cast<rialto::OrderId>(index + 1);
        workload.push_back({
            .sell = {{1, order_id}, rialto::Side::Sell, 101, 1},
            .buy = {{2, order_id}, rialto::Side::Buy, 1},
        });
    }
    return workload;
}

Counts runWorkload(rialto::OrderBook& book, std::vector<OrderPair>& workload) {
    Counts counts;
    for (OrderPair& pair : workload) {
        if (const auto trades = book.matchLimitOrder(pair.sell)) {
            ++counts.accepted_orders;
            counts.fills += trades->size();
        }
        if (const auto trades = book.matchMarketOrder(pair.buy)) {
            ++counts.accepted_orders;
            counts.fills += trades->size();
        }
    }
    return counts;
}

bool completed(const Counts& counts, const rialto::OrderBook& book) {
    return counts.accepted_orders == submission_count && counts.fills == pair_count && book.empty();
}

} // namespace

int main() {
    auto workload = makeWorkload();
    {
        auto warmup_workload = workload;
        rialto::OrderBook warmup_book;
        const Counts counts = runWorkload(warmup_book, warmup_workload);
        if (!completed(counts, warmup_book)) {
            std::cerr << "Warm-up did not accept every submission, fill every pair, and leave an empty book.\n";
            return 1;
        }
    }

    rialto::OrderBook book;
    const auto start = std::chrono::steady_clock::now();
    const Counts counts = runWorkload(book, workload);
    const auto finish = std::chrono::steady_clock::now();

    if (!completed(counts, book)) {
        std::cerr << "Expected " << submission_count << " accepted submissions and " << pair_count
                  << " fills with an empty book. Got " << counts.accepted_orders
                  << " accepted submissions and " << counts.fills << " fills.\n";
        return 1;
    }

    const double elapsed_seconds = std::chrono::duration<double>(finish - start).count();
    if (elapsed_seconds <= 0.0) {
        std::cerr << "The timed workload needs a positive duration.\n";
        return 1;
    }

    const double submissions_per_second = static_cast<double>(submission_count) / elapsed_seconds;
    std::cout << "Accepted submissions: " << counts.accepted_orders << '\n'
              << "Fills: " << counts.fills << '\n'
              << std::fixed << std::setprecision(6)
              << "Elapsed seconds: " << elapsed_seconds << '\n'
              << std::setprecision(0)
              << "Submissions per second: " << submissions_per_second << '\n';
    return 0;
}
