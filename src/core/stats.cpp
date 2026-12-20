#include "core/stats.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace throng {

std::int64_t percentileNearestRank(std::span<const std::int64_t> sortedNs, double percent) {
    if (sortedNs.empty()) throw std::invalid_argument("percentile of an empty sample");
    if (percent <= 0.0) return sortedNs.front();
    const auto n = static_cast<double>(sortedNs.size());
    auto rank = static_cast<std::size_t>(std::ceil(percent / 100.0 * n));
    rank = std::clamp<std::size_t>(rank, 1, sortedNs.size());
    return sortedNs[rank - 1];
}

TickStats computeStats(std::span<const std::int64_t> tickNs) {
    TickStats s;
    if (tickNs.empty()) return s;
    std::vector<std::int64_t> sorted(tickNs.begin(), tickNs.end());
    std::sort(sorted.begin(), sorted.end());
    double sum = 0.0;
    for (std::int64_t v : sorted) sum += static_cast<double>(v);
    s.samples = sorted.size();
    s.medianUs = static_cast<double>(percentileNearestRank(sorted, 50.0)) / 1000.0;
    s.p95Us = static_cast<double>(percentileNearestRank(sorted, 95.0)) / 1000.0;
    s.p99Us = static_cast<double>(percentileNearestRank(sorted, 99.0)) / 1000.0;
    s.maxUs = static_cast<double>(sorted.back()) / 1000.0;
    s.meanUs = sum / static_cast<double>(sorted.size()) / 1000.0;
    return s;
}

} // namespace throng
