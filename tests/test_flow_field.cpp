#include "core/rng.h"
#include "sim/nav/city.h"
#include "sim/nav/flow_field.h"

#include <doctest/doctest.h>

#include <vector>

using namespace throng;
using namespace throng::nav;

namespace {

std::uint32_t randomWalkable(const NavGrid& g, std::uint32_t i, std::uint32_t stream) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const auto c = static_cast<std::uint32_t>(rng::bits(42, i, attempt, stream) % g.blocked.size());
        if (g.walkable(c)) return c;
    }
}

} // namespace

TEST_CASE("flow field: from any walkable cell, the directions walk a shortest path to the destination") {
    const NavGrid g = city::generate(220.0f, 4);
    FlowFieldBuilder builder(g);
    AStar search(g);
    FlowField field;
    for (std::uint32_t d = 0; d < 3; ++d) {
        const std::uint32_t dest = randomWalkable(g, d, 1);
        builder.begin(field, dest);
        std::uint64_t used = 0;
        REQUIRE(builder.run(0xFFFFFFFFu, used) == FlowFieldBuilder::Status::Done);
        CHECK(field.complete);
        CHECK(used == g.walkableCount()); // the city is connected: every walkable cell settled once
        for (std::uint32_t i = 0; i < 30; ++i) {
            const std::uint32_t from = randomWalkable(g, i, 2 + d);
            std::uint32_t cell = from, cost = 0, steps = 0;
            bool legal = true;
            while (legal && field.direction[cell] != kArrived && steps < g.blocked.size()) {
                const std::uint8_t code = field.direction[cell];
                legal = code < 8;
                if (!legal) break;
                const std::uint32_t next = stepCell(g, cell, code);
                std::uint32_t step = 0;
                forEachStep(g, cell, [&](std::uint32_t n, std::uint32_t s) {
                    if (n == next) step = s;
                });
                legal = step != 0;
                cost += step + g.extra[next];
                cell = next;
                ++steps;
            }
            search.begin(from, dest);
            std::uint64_t u = 0;
            search.run(0xFFFFFFFFu, u);
            INFO("destination " << d << ", start " << i);
            CHECK(legal);
            CHECK(cell == dest);
            CHECK(cost == search.cost());
        }
    }
}

TEST_CASE("flow field: built in slices, the same field") {
    const NavGrid g = city::generate(150.0f, 9);
    FlowFieldBuilder a(g), b(g);
    FlowField whole, sliced;
    const std::uint32_t dest = randomWalkable(g, 0, 7);
    std::uint64_t u1 = 0, u2 = 0;
    a.begin(whole, dest);
    a.run(0xFFFFFFFFu, u1);
    b.begin(sliced, dest);
    while (b.run(333, u2) == FlowFieldBuilder::Status::Running) CHECK_FALSE(sliced.complete);
    CHECK(sliced.complete);
    CHECK(whole.direction == sliced.direction);
    CHECK(u1 == u2);
}

TEST_CASE("flow field: walls and closed rooms stay unreached; direction vectors are unit length") {
    NavGrid g;
    g.reset(12, 12, 1.0f);
    for (std::uint32_t k = 5; k <= 9; ++k)
        g.blocked[g.index(k, 5)] = g.blocked[g.index(k, 9)] = g.blocked[g.index(5, k)] = g.blocked[g.index(9, k)] = 1;
    FlowFieldBuilder builder(g);
    FlowField field;
    builder.begin(field, g.index(1, 1));
    std::uint64_t used = 0;
    builder.run(0xFFFFFFFFu, used);
    CHECK(field.direction[g.index(7, 7)] == kUnreached);
    CHECK(field.direction[g.index(5, 5)] == kUnreached);
    CHECK(field.direction[g.index(11, 11)] < 8);
    for (std::uint8_t c = 0; c < 8; ++c) {
        const Vec2 v = directionVector(c);
        CHECK(lengthSquared(v) == doctest::Approx(1.0f).epsilon(1e-6));
    }
}
