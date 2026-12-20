#include "bench/bench.h"
#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <sstream>
#include <vector>

using namespace throng;

namespace {

std::uint64_t runAndHash(std::string_view impl, std::uint64_t seed, std::uint32_t agents, std::uint32_t ticks) {
    ScenarioConfig sc;
    sc.seed = seed;
    sc.agentCount = agents;
    auto sim = makeSimulation(impl, sc, {});
    REQUIRE(sim);
    for (std::uint32_t t = 0; t < ticks; ++t) sim->step();
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    return fingerprint(snap);
}

int compareWithNaive(std::uint32_t agents, float density, std::uint32_t ticks, std::string& report) {
    Options o;
    o.headless = true;
    o.impl = "grid";
    o.compareWith = "naive";
    o.scenario.agentCount = agents;
    o.scenario.density = density;
    o.warmup = 0;
    o.ticks = ticks;
    std::ostringstream out, err;
    const int code = runCompare(o, out, err);
    report = out.str() + err.str();
    return code;
}

} // namespace

TEST_CASE("grid: reproduces the naive reference fingerprint (500 agents, seed 1, 300 ticks)") {
    CHECK(runAndHash("grid", 1, 500, 300) == 0x22ad19bd7939dcbbull);
}

TEST_CASE("grid: identical to naive at every tick") {
    std::string report;
    CHECK(compareWithNaive(1000, 0.25f, 300, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("grid: a world smaller than one cell still matches naive") {
    std::string report;
    CHECK(compareWithNaive(8, 4.0f, 200, report) == 0); // side ~1.4 m < neighbor radius: a single cell
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("grid: tests far fewer candidates than naive") {
    ScenarioConfig sc;
    sc.agentCount = 4000;
    auto sim = makeSimulation("grid", sc, {});
    REQUIRE(sim);
    for (int t = 0; t < 10; ++t) sim->step();
    const double perAgentTick = static_cast<double>(sim->neighborTests()) / (4000.0 * 10.0);
    MESSAGE("grid candidates per agent per tick: " << perAgentTick);
    CHECK(perAgentTick > 1.0);  // at least self
    CHECK(perAgentTick < 40.0); // 9 cells of ~4 m^2 at 0.25 agents/m^2 is ~9; naive would be 4000
}

TEST_CASE("grid: single thread only") {
    CHECK(makeSimulation("grid", {}, RunOptions{6}) == nullptr);
}

TEST_CASE("uniform grid: counting sort keeps every index once, ascending inside each cell") {
    std::vector<Vec2> pos;
    const float side = 50.0f;
    for (std::uint32_t i = 0; i < 3000; ++i) {
        pos.push_back({rng::uniform(0.0f, side, 9, i, 0, 1), rng::uniform(0.0f, side, 9, i, 0, 2)});
    }
    pos.push_back({0.0f, 0.0f}); // corners and borders land in edge cells
    pos.push_back({side, side});
    pos.push_back({side, 0.0f});

    UniformGrid g;
    g.build(pos, side, steer::kNeighborRadius);
    CHECK(g.cellSize() >= steer::kNeighborRadius);
    std::vector<int> seen(pos.size(), 0);
    for (std::uint32_t cy = 0; cy < g.dim(); ++cy) {
        for (std::uint32_t cx = 0; cx < g.dim(); ++cx) {
            const auto c = g.cell(cx, cy);
            CHECK(std::is_sorted(c.begin(), c.end()));
            for (std::uint32_t i : c) {
                ++seen[i];
                CHECK(g.cellCoord(pos[i].x) == cx);
                CHECK(g.cellCoord(pos[i].y) == cy);
            }
        }
    }
    CHECK(std::all_of(seen.begin(), seen.end(), [](int s) { return s == 1; }));
}

TEST_CASE("uniform grid: every pair closer than the radius is in the 3x3 block") {
    std::vector<Vec2> pos;
    const float side = 40.0f;
    for (std::uint32_t i = 0; i < 2000; ++i) {
        pos.push_back({rng::uniform(0.0f, side, 4, i, 0, 1), rng::uniform(0.0f, side, 4, i, 0, 2)});
    }
    UniformGrid g;
    g.build(pos, side, steer::kNeighborRadius);
    std::vector<char> found(pos.size());
    int missed = 0;
    for (std::size_t i = 0; i < pos.size(); ++i) {
        std::fill(found.begin(), found.end(), 0);
        g.forEachNearbyCell(pos[i], [&](std::span<const std::uint32_t> c) {
            for (std::uint32_t j : c) found[j] = 1;
        });
        for (std::size_t j = 0; j < pos.size(); ++j) {
            if (lengthSquared(pos[i] - pos[j]) < steer::kNeighborRadius2 && !found[j]) ++missed;
        }
    }
    CHECK(missed == 0);
}
