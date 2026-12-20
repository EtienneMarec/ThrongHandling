#include "core/stats.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>
#include <vector>

using namespace throng;

TEST_CASE("nearest-rank percentiles on 1..100") {
    std::vector<std::int64_t> v(100);
    for (int i = 0; i < 100; ++i) v[i] = (i + 1) * 1000; // 1..100 microseconds
    std::shuffle(v.begin(), v.end(), std::mt19937(3));   // input order must not matter

    const TickStats s = computeStats(v);
    CHECK(s.samples == 100);
    CHECK(s.medianUs == 50.0);
    CHECK(s.p95Us == 95.0);
    CHECK(s.p99Us == 99.0);
    CHECK(s.maxUs == 100.0);
    CHECK(s.meanUs == doctest::Approx(50.5));
}

TEST_CASE("percentiles of tiny samples") {
    const std::vector<std::int64_t> one = {7};
    CHECK(percentileNearestRank(one, 50.0) == 7);
    CHECK(percentileNearestRank(one, 99.0) == 7);

    const std::vector<std::int64_t> three = {1, 2, 3};
    CHECK(percentileNearestRank(three, 50.0) == 2);
    CHECK(percentileNearestRank(three, 99.0) == 3);
    CHECK(percentileNearestRank(three, 0.0) == 1);
}
