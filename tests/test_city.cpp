#include "sim/nav/city.h"

#include <doctest/doctest.h>

#include <vector>

using namespace throng;

namespace {

// Walkable cells reachable from the first walkable cell, 4-connected.
std::size_t reachable(const NavGrid& g) {
    std::vector<std::uint8_t> seen(g.blocked.size(), 0);
    std::vector<std::uint32_t> stack;
    for (std::uint32_t c = 0; c < g.blocked.size(); ++c) {
        if (g.walkable(c)) {
            stack.push_back(c);
            seen[c] = 1;
            break;
        }
    }
    std::size_t count = 0;
    while (!stack.empty()) {
        const std::uint32_t c = stack.back();
        stack.pop_back();
        ++count;
        const auto x = static_cast<std::int64_t>(g.cellX(c)), y = static_cast<std::int64_t>(g.cellY(c));
        const std::int64_t nx[4] = {x + 1, x - 1, x, x}, ny[4] = {y, y, y + 1, y - 1};
        for (int k = 0; k < 4; ++k) {
            if (!g.walkable(nx[k], ny[k])) continue;
            const std::uint32_t n = g.index(static_cast<std::uint32_t>(nx[k]), static_cast<std::uint32_t>(ny[k]));
            if (!seen[n]) {
                seen[n] = 1;
                stack.push_back(n);
            }
        }
    }
    return count;
}

} // namespace

TEST_CASE("city: every walkable cell reaches every other one, for many seeds and sizes") {
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        for (float side : {10.0f, 50.0f, 200.0f, 633.0f}) {
            const NavGrid g = city::generate(side, seed);
            INFO("seed=" << seed << " side=" << side);
            REQUIRE(g.walkableCount() > 0);
            CHECK(reachable(g) == g.walkableCount());
        }
    }
}

TEST_CASE("city: same seed, same city; another seed, another city") {
    const NavGrid a = city::generate(400.0f, 1), b = city::generate(400.0f, 1), c = city::generate(400.0f, 2);
    CHECK(a.blocked == b.blocked);
    CHECK(a.blocked != c.blocked);
}

TEST_CASE("city: walls, squares and buildings in plausible shares") {
    const NavGrid g = city::generate(1000.0f, 7);
    const double walkable = static_cast<double>(g.walkableCount()) / static_cast<double>(g.blocked.size());
    INFO("walkable share " << walkable);
    CHECK(walkable > 0.85);
    CHECK(walkable < 0.97);
    // A world too small for a block is open ground.
    CHECK(city::generate(30.0f, 1).walkableCount() == 30u * 30u);
}
