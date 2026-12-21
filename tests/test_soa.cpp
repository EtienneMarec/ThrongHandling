#include "bench/bench.h"
#include "sim/simulation.h"
#include "sim/soa/soa_sim.h"

#include <doctest/doctest.h>

#include <sstream>
#include <vector>

using namespace throng;

namespace {

std::unique_ptr<Simulation> make(std::string_view impl, std::uint32_t agents) {
    ScenarioConfig sc;
    sc.seed = 1;
    sc.agentCount = agents;
    auto sim = makeSimulation(impl, sc, {});
    REQUIRE(sim);
    return sim;
}

int compareWith(std::string_view other, std::uint32_t agents, float density, std::uint32_t ticks,
                std::string& report) {
    Options o;
    o.headless = true;
    o.impl = "soa";
    o.compareWith = std::string(other);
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

TEST_CASE("soa: reproduces the naive reference fingerprint (500 agents, seed 1, 300 ticks)") {
    auto sim = make("soa", 500);
    for (int t = 0; t < 300; ++t) sim->step();
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    CHECK(fingerprint(snap) == 0x22ad19bd7939dcbbull);
}

TEST_CASE("soa: identical to naive at every tick") {
    std::string report;
    CHECK(compareWith("naive", 1000, 0.25f, 300, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("soa: a world smaller than one cell still matches naive") {
    std::string report;
    CHECK(compareWith("naive", 8, 4.0f, 200, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("soa: identical to grid on a larger world, and tests the same candidates") {
    std::string report;
    CHECK(compareWith("grid", 20000, 0.25f, 100, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);

    auto soa = make("soa", 5000);
    auto grid = make("grid", 5000);
    for (int t = 0; t < 20; ++t) {
        soa->step();
        grid->step();
    }
    CHECK(soa->neighborTests() == grid->neighborTests()); // same 3x3 cells, read as 3 rows instead of 9 cells
}

TEST_CASE("soa: single thread only") {
    CHECK(makeSimulation("soa", {}, RunOptions{6}) == nullptr);
}

TEST_CASE("soa: the phase-split profile step gives the same state as the fused step") {
    ScenarioConfig sc;
    sc.agentCount = 3000;
    SoaSimulation fused(sc), phased(sc);
    std::vector<AgentSnapshot> a, b;
    for (int t = 0; t < 100; ++t) {
        fused.step();
        if (t % 3 == 0) phased.step();
        else phased.stepPhased(); // mixed, as the bench alternates them
        fused.snapshot(a);
        phased.snapshot(b);
        REQUIRE(fingerprint(a) == fingerprint(b));
    }
    CHECK(fused.neighborTests() == phased.neighborTests());
}

TEST_CASE("interleave: A/B timing of soa and grid reports the same final state") {
    Options o;
    o.headless = true;
    o.impl = "grid";
    o.interleaveWith = "soa";
    o.scenario.agentCount = 2000;
    o.warmup = 5;
    o.ticks = 20;
    std::ostringstream out, err;
    CHECK(runInterleave(o, out, err) == 0);
    const std::string report = out.str() + err.str();
    INFO(report);
    CHECK(out.str().find("pair ratio soa/grid") != std::string::npos);
    CHECK(out.str().find("same final fingerprint") != std::string::npos);
}
