#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// Tick-time statistics. Percentiles use the nearest-rank method: the p-th percentile of n sorted
// samples is the sample of rank ceil(p/100 * n) (1-based). tools/stats.py uses the same definition.

namespace throng {

struct TickStats {
    std::size_t samples = 0;
    double medianUs = 0.0;
    double p95Us = 0.0;
    double p99Us = 0.0;
    double maxUs = 0.0;
    double meanUs = 0.0;
};

// `sortedNs` must be sorted in increasing order.
std::int64_t percentileNearestRank(std::span<const std::int64_t> sortedNs, double percent);

// Takes tick durations in nanoseconds, in any order.
TickStats computeStats(std::span<const std::int64_t> tickNs);

} // namespace throng
