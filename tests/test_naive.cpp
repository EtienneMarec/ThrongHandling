#include "sim/common/steering.h"
#include "sim/simulation.h"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace throng;

namespace {

std::unique_ptr<Simulation> makeNaive(std::uint64_t seed, std::uint32_t agents) {
    ScenarioConfig sc;
    sc.seed = seed;
    sc.agentCount = agents;
    auto sim = makeSimulation("naive", sc, {});
    REQUIRE(sim);
    return sim;
}

std::uint64_t runAndHash(std::uint64_t seed, std::uint32_t agents, std::uint32_t ticks) {
    auto sim = makeNaive(seed, agents);
    for (std::uint32_t t = 0; t < ticks; ++t) sim->step();
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    return fingerprint(snap);
}

int pairsCloserThan(const std::vector<AgentSnapshot>& s, float d) {
    int count = 0;
    for (std::size_t i = 0; i < s.size(); ++i)
        for (std::size_t j = i + 1; j < s.size(); ++j)
            if (lengthSquared(s[i].position - s[j].position) < d * d) ++count;
    return count;
}

} // namespace

TEST_CASE("naive: same seed gives the same fingerprint, a different seed does not") {
    CHECK(runAndHash(1, 300, 200) == runAndHash(1, 300, 200));
    CHECK(runAndHash(1, 300, 200) != runAndHash(2, 300, 200));
}

// Reference fingerprint of the step 1 behavior. Every later version (grid, SoA, threads) must reproduce the
// naive state exactly. If a deliberate change to the behaviors moves this value, update it in the same commit
// and say so in the commit message; any other change to it is a bug.
TEST_CASE("naive: reference fingerprint (500 agents, seed 1, 300 ticks)") {
    CHECK(runAndHash(1, 500, 300) == 0x22ad19bd7939dcbbull);
}

TEST_CASE("separation: only neighbors strictly inside the radius push, as 1/d") {
    const Vec2 self{10.0f, 10.0f};
    Vec2 s = steer::addSeparation({0.0f, 0.0f}, self, {11.0f, 10.0f});
    CHECK(s.x == -1.0f);
    CHECK(s.y == 0.0f);
    s = steer::addSeparation({0.0f, 0.0f}, self, {10.0f, 10.5f}); // d = 0.5 -> push of 2
    CHECK(s.y == -2.0f);
    CHECK(steer::addSeparation({0.0f, 0.0f}, self, self) == Vec2{0.0f, 0.0f});
    CHECK(steer::addSeparation({0.0f, 0.0f}, self, {10.0f + steer::kNeighborRadius, 10.0f}) == Vec2{0.0f, 0.0f});
}

TEST_CASE("an isolated agent reaches its goal, then draws a new one, never above max speed") {
    steer::AgentState s;
    s.position = {50.0f, 50.0f};
    s.goal = {58.0f, 44.0f}; // 10 m away
    s.wander = {1.0f, 0.0f};
    int goalsReached = 0;
    for (std::uint32_t t = 0; t < 60 * 30; ++t) {
        const steer::AgentState n = steer::integrate(s, {0.0f, 0.0f}, 100.0f, 1, 7, t);
        CHECK(lengthSquared(n.velocity) <= steer::kMaxSpeed * steer::kMaxSpeed * 1.0001f);
        CHECK(lengthSquared(n.wander) == doctest::Approx(1.0f));
        if (!(n.goal == s.goal)) {
            ++goalsReached;
            CHECK(lengthSquared(n.goal - n.position) <= steer::kGoalRange * steer::kGoalRange * 1.0001f);
        }
        s = n;
    }
    CHECK(goalsReached >= 3); // 30 s at up to 1.5 m/s with goals at most 20 m away
}

TEST_CASE("naive: agents stay in the world, under max speed, and spread apart") {
    auto sim = makeNaive(3, 400);
    std::vector<AgentSnapshot> snap;
    sim->snapshot(snap);
    const int closeAtSpawn = pairsCloserThan(snap, 0.5f);
    for (int t = 0; t < 300; ++t) sim->step();
    sim->snapshot(snap);
    const float side = sim->worldSide();
    for (const AgentSnapshot& a : snap) {
        CHECK(a.position.x >= 0.0f);
        CHECK(a.position.x <= side);
        CHECK(a.position.y >= 0.0f);
        CHECK(a.position.y <= side);
        CHECK(lengthSquared(a.velocity) <= steer::kMaxSpeed * steer::kMaxSpeed * 1.0001f);
    }
    MESSAGE("pairs closer than 0.5 m: " << closeAtSpawn << " at spawn, " << pairsCloserThan(snap, 0.5f) << " after 5 s");
    CHECK(pairsCloserThan(snap, 0.5f) * 4 < closeAtSpawn);
}

TEST_CASE("naive: single thread only") {
    CHECK(makeSimulation("naive", {}, RunOptions{6}) == nullptr);
}
