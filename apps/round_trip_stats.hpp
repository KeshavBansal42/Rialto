#pragma once

#include <algorithm>
#include <cassert>
#include <chrono>
#include <span>

namespace rialto {

struct RoundTripPercentiles {
    double p50_us;
    std::chrono::microseconds p95;
};

inline RoundTripPercentiles sortAndSummarizeRoundTrips(std::span<std::chrono::microseconds> samples) {
    assert(!samples.empty());
    std::sort(samples.begin(), samples.end());

    const auto count = samples.size();
    const auto lower_middle = samples[(count - 1) / 2];
    const auto upper_middle = samples[count / 2];
    const auto p50_us = (static_cast<double>(lower_middle.count()) +
                         static_cast<double>(upper_middle.count())) / 2.0;

    // ceil(0.95 * count) equals count - floor(count / 20).
    const auto p95_rank = count - count / 20;
    return {p50_us, samples[p95_rank - 1]};
}

} // namespace rialto
