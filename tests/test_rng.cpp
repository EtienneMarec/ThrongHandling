#include "core/rng.h"

#include <doctest/doctest.h>

using namespace throng;

TEST_CASE("splitmix64 matches the reference first output") {
    // First output of SplitMix64 seeded with 0 (reference implementation by Sebastiano Vigna).
    CHECK(rng::splitmix64(0) == 0xE220A8397B1DCDAFull);
}

TEST_CASE("rng is a pure function of its counters") {
    CHECK(rng::bits(7, 3, 10, 1) == rng::bits(7, 3, 10, 1));
    CHECK(rng::bits(7, 3, 10, 1) != rng::bits(8, 3, 10, 1));
    CHECK(rng::bits(7, 3, 10, 1) != rng::bits(7, 4, 10, 1));
    CHECK(rng::bits(7, 3, 10, 1) != rng::bits(7, 3, 11, 1));
    CHECK(rng::bits(7, 3, 10, 1) != rng::bits(7, 3, 10, 2));
}

TEST_CASE("uniform01 stays in [0, 1) and covers the range") {
    float lo = 1.0f, hi = 0.0f;
    double sum = 0.0;
    constexpr int kSamples = 100000;
    for (std::uint32_t i = 0; i < kSamples; ++i) {
        const float u = rng::uniform01(42, i, 0, 0);
        REQUIRE(u >= 0.0f);
        REQUIRE(u < 1.0f);
        lo = u < lo ? u : lo;
        hi = u > hi ? u : hi;
        sum += u;
    }
    CHECK(lo < 0.001f);
    CHECK(hi > 0.999f);
    CHECK(sum / kSamples == doctest::Approx(0.5).epsilon(0.01));
}
