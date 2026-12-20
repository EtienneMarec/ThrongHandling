#include "bench/bench.h"
#include "sim/simulation.h"

#include <doctest/doctest.h>

#include <sstream>
#include <vector>

using namespace throng;

namespace {

std::uint64_t runAndHash(std::uint64_t seed, std::uint32_t agents, std::uint32_t ticks) {
    ScenarioConfig sc;
    sc.seed = seed;
    sc.agentCount = agents;
    auto sim = makeSimulation("drift", sc, {});
    REQUIRE(sim);
    for (std::uint32_t t = 0; t < ticks; ++t) sim->step();
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    return fingerprint(snap);
}

} // namespace

TEST_CASE("same seed gives the same fingerprint, a different seed does not") {
    CHECK(runAndHash(1, 2000, 600) == runAndHash(1, 2000, 600));
    CHECK(runAndHash(1, 2000, 600) != runAndHash(2, 2000, 600));
    CHECK(runAndHash(1, 2000, 0) != runAndHash(1, 2000, 1));
}

TEST_CASE("drift agents stay inside the world and keep their speed") {
    ScenarioConfig sc;
    sc.agentCount = 3000;
    auto sim = makeSimulation("drift", sc, {});
    REQUIRE(sim);
    for (int t = 0; t < 2000; ++t) sim->step();
    CHECK(sim->tick() == 2000);

    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    REQUIRE(snap.size() == 3000);
    const float side = sim->worldSide();
    for (std::size_t i = 0; i < snap.size(); ++i) {
        REQUIRE(snap[i].id == i);
        REQUIRE(snap[i].position.x >= 0.0f);
        REQUIRE(snap[i].position.x <= side);
        REQUIRE(snap[i].position.y >= 0.0f);
        REQUIRE(snap[i].position.y <= side);
        const float speed2 = lengthSquared(snap[i].velocity);
        REQUIRE(speed2 >= 0.99f * 0.99f);
        REQUIRE(speed2 <= 1.51f * 1.51f);
    }
}

TEST_CASE("world side follows the constant density") {
    ScenarioConfig sc;
    sc.agentCount = 10000;
    sc.density = 0.25f;
    CHECK(sc.worldSide() == doctest::Approx(200.0f));
}

TEST_CASE("unknown implementations and unsupported thread counts are refused") {
    CHECK(makeSimulation("nope", {}, {}) == nullptr);
    CHECK(makeSimulation("drift", {}, RunOptions{4}) == nullptr);
}

TEST_CASE("compare mode reports identical runs") {
    Options o;
    o.headless = true;
    o.impl = "drift";
    o.compareWith = "drift";
    o.scenario.agentCount = 500;
    o.warmup = 0;
    o.ticks = 200;
    std::ostringstream out, err;
    CHECK(runCompare(o, out, err) == 0);
    CHECK(out.str().find("IDENTICAL") == 0);
}
