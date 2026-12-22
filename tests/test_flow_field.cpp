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

TEST_CASE("flow field: with a crowd map, routes leave a crowded street and the side of those who walk against them") {
    // Two parallel corridors between two open ends; both ways round have the same length.
    NavGrid g;
    g.reset(30, 9, 1.0f);
    for (std::uint32_t x = 5; x < 25; ++x)
        for (const std::uint32_t y : {0u, 4u, 8u}) g.blocked[g.index(x, y)] = 1;
    const std::uint32_t from = g.index(1, 4), dest = g.index(28, 4);
    FlowFieldBuilder builder(g);
    FlowField field;
    std::uint64_t used = 0;
    auto rowAtMiddle = [&](const CrowdMap* crowd) {
        builder.begin(field, dest, crowd);
        builder.run(0xFFFFFFFFu, used);
        std::uint32_t cell = from;
        while (g.cellX(cell) < 15) cell = stepCell(g, cell, field.direction[cell]);
        return g.cellY(cell);
    };
    CrowdMap empty(g);
    const std::uint32_t usual = rowAtMiddle(nullptr);
    CHECK(rowAtMiddle(&empty) == usual); // nobody: the same field

    // One agent per cell in the corridor used so far, walking the same way: the other corridor is better.
    const bool low = usual < 4;
    CrowdMap busy(g);
    for (int k = 0; k < 8; ++k) {
        for (std::uint32_t x = 5; x < 25; ++x)
            for (std::uint32_t y = low ? 1 : 5; y < (low ? 4u : 8u); ++y) busy.add(g.index(x, y), 0);
        busy.endSample();
        busy.update();
    }
    CHECK((rowAtMiddle(&busy) < 4) != low);

    // The same agents in both corridors, but in one of them they walk west, against the route.
    for (const bool westLow : {true, false}) {
        CrowdMap lanes(g);
        for (int k = 0; k < 8; ++k) {
            for (std::uint32_t x = 5; x < 25; ++x)
                for (std::uint32_t y = 1; y < 8; ++y)
                    if (y != 4) lanes.add(g.index(x, y), (y < 4) == westLow ? 1 : 0);
            lanes.endSample();
            lanes.update();
        }
        CHECK((rowAtMiddle(&lanes) < 4) != westLow);
    }
}

TEST_CASE("crowd map: a step costs more for each agent, more still against it; the average follows the samples") {
    NavGrid g;
    g.reset(4, 4, 1.0f);
    CrowdMap map(g);
    for (int k = 0; k < 20; ++k) {
        for (int s = 0; s < 3; ++s) {
            map.add(5, 0); // two agents walking east
            map.add(5, 0);
            map.add(5, 9); // no direction: ignored
            map.endSample();
        }
        map.update();
    }
    // The averages round down, by at most 2 steps of 1/64 agent out of the 128 of two agents, and the cost by 1.
    const auto near = [](std::uint32_t a, std::uint32_t b) { return a <= b && 128 * (a + 1) >= 126 * b; };
    CHECK(near(map.cost(5, 0), 2 * CrowdMap::kAgentCost));                            // with them
    CHECK(near(map.cost(5, 2), 2 * CrowdMap::kAgentCost));                            // across
    CHECK(near(map.cost(5, 1), 2 * (CrowdMap::kAgentCost + CrowdMap::kAgainstCost))); // against
    CHECK(near(map.cost(5, 7), 2 * (CrowdMap::kAgentCost + CrowdMap::kAgainstCost))); // south-west: against too
    CHECK(map.cost(6, 1) == 0);
    for (int k = 0; k < 20; ++k) { // they left
        map.endSample();
        map.update();
    }
    CHECK(map.cost(5, 1) == 0);
}
