#include "bench/bench.h"
#include "sim/simulation.h"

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
    o.impl = "simd";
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

TEST_CASE("simd: reproduces the naive reference fingerprint (500 agents, seed 1, 300 ticks)") {
    auto sim = make("simd", 500);
    for (int t = 0; t < 300; ++t) sim->step();
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    CHECK(fingerprint(snap) == 0x22ad19bd7939dcbbull);
}

TEST_CASE("simd: identical to naive at every tick, agent count not a multiple of 8") {
    std::string report;
    CHECK(compareWith("naive", 1001, 0.25f, 300, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("simd: dense crowd, rows longer than 8 candidates and more than 8 terms (scalar path), still matches naive") {
    std::string report;
    CHECK(compareWith("naive", 1500, 3.0f, 200, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("simd: middle density, agents with up to 8 terms and agents with more mixed, still matches naive") {
    std::string report;
    CHECK(compareWith("naive", 2000, 0.7f, 200, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("simd: fewer agents than one vector, in a world smaller than one cell") {
    std::string report;
    CHECK(compareWith("naive", 5, 4.0f, 200, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("simd: identical to soa on a larger world, and tests the same candidates") {
    std::string report;
    CHECK(compareWith("soa", 20000, 0.25f, 100, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);

    auto simd = make("simd", 5000);
    auto soa = make("soa", 5000);
    for (int t = 0; t < 20; ++t) {
        simd->step();
        soa->step();
    }
    CHECK(simd->neighborTests() == soa->neighborTests());
}

TEST_CASE("simd: runs on several threads (step 4, tests in test_threads.cpp)") {
    CHECK(makeSimulation("simd", {}, RunOptions{6}) != nullptr);
}
