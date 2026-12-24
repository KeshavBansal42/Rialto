#include <array>
#include <chrono>
#include <iostream>

#include "round_trip_stats.hpp"

int main() {
    using namespace std::chrono_literals;
    std::array samples{
        20us, 19us, 18us, 17us, 16us, 15us, 14us, 13us, 12us, 11us,
        10us, 9us, 8us, 7us, 6us, 5us, 4us, 3us, 2us, 1us,
    };
    const auto summary = rialto::sortAndSummarizeRoundTrips(samples);
    if (summary.p50_us != 10.5 || summary.p95 != 19us) {
        std::cerr << "Expected p50 of 10.5 us and p95 of 19 us, got "
                  << summary.p50_us << " us and " << summary.p95.count() << " us.\n";
        return 1;
    }
    return 0;
}
