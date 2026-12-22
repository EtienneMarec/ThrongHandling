#include "bench/scene_metrics.h"
#include "core/rng.h"
#include "sim/avoid/avoid_sim.h"
#include "sim/nav/walls.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

using namespace throng;

namespace {

ScenarioConfig sceneScenario(SceneKind kind, std::uint32_t agents, std::uint64_t seed = 1) {
    ScenarioConfig s;
    s.scene = kind;
    s.agentCount = agents;
    s.seed = seed;
    return s;
}

struct Case {
    SceneKind kind;
    std::uint32_t agents;
};
const Case kCases[] = {{SceneKind::Crossing, 400}, {SceneKind::Door, 300}, {SceneKind::DoorBothWays, 300}, {SceneKind::Circle, 200},
                       {SceneKind::DoorLanes, 300}, {SceneKind::DoorTurns, 300}};

const AvoidMethod kMethods[] = {AvoidMethod::Separation, AvoidMethod::Orca, AvoidMethod::Rvo};

// Long enough for the first agents to leave every scene.
void checkRun(AvoidMethod method, std::span<const Case> cases) {
    for (const Case c : cases) {
        INFO(sceneName(c.kind));
        AvoidSimulation a(sceneScenario(c.kind, c.agents), method), b(sceneScenario(c.kind, c.agents), method);
        std::vector<AgentSnapshot> sa, sb;
        std::uint32_t inWall = 0, different = 0, back = 0, before = a.presentCount();
        for (std::uint32_t t = 0; t < 2400; ++t) {
            a.step();
            b.step();
            a.snapshot(sa);
            b.snapshot(sb);
            different += fingerprint(sa) != fingerprint(sb);
            for (const AgentSnapshot& s : sa) inWall += !isOpen(a.scene().grid, s.position);
            back += a.presentCount() > before;
            before = a.presentCount();
        }
        CHECK(different == 0);
        CHECK(inWall == 0);
        CHECK(back == 0);
        CHECK(a.presentCount() < c.agents);
    }
}

} // namespace

TEST_CASE("scenes: agents start on open ground, apart from each other, and depend on the seed") {
    for (const Case c : kCases) {
        INFO(sceneName(c.kind));
        for (const std::uint32_t n : {c.agents, sceneCapacity(c.kind)}) {
            const Scene s = makeScene(c.kind, n, 1);
            REQUIRE(s.agents.size() == n);
            std::uint32_t bad = 0;
            for (std::size_t i = 0; i < n; ++i) {
                if (!isOpen(s.grid, s.agents[i].start) || s.finished(s.agents[i], s.agents[i].start)) ++bad;
                if (!(s.agents[i].pathLength > 0.0f)) ++bad;
                for (std::size_t j = i + 1; j < n; ++j)
                    if (lengthSquared(s.agents[i].start - s.agents[j].start) < 4.0f * kAgentRadius * kAgentRadius) ++bad;
            }
            CHECK(bad == 0);
            CHECK_FALSE(makeScene(c.kind, n, 2).agents[0].start == s.agents[0].start);
        }
    }
}

TEST_CASE("scenes: an agent alone reaches its finish in the time of the shortest way") {
    for (const AvoidMethod method : kMethods)
    for (const Case c : kCases) {
        INFO(sceneName(c.kind));
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            AvoidSimulation sim(sceneScenario(c.kind, 1, seed), method);
            SceneMetrics m(sim.scene());
            while (sim.tick() < 7200 && sim.presentCount() > 0) {
                sim.step();
                m.add(sim.tick(), sim.positions(), sim.velocities(), sim.finishTicks());
            }
            const SceneReport r = m.report();
            CHECK(r.finishedShare == 1.0);
            // Plus the time to get to full speed (0.5 s at 3 m/s2 would lose 0.25 s; "arrive" eases in slower).
            CHECK(r.timeRatioP50 > 0.99);
            // Keeping right makes an agent that starts on the wrong side of the door walk around: up to 45 % longer.
            CHECK(r.timeRatioP50 < (c.kind == SceneKind::DoorLanes ? 1.5 : 1.25));
            CHECK(r.stuckEvents == 0);
        }
    }
}

TEST_CASE("avoid sim (separation): same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Separation, kCases);
}

TEST_CASE("avoid sim (ORCA): same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Orca, kCases);
}

// One test per scene: this method is slow, ctest runs them at the same time.
TEST_CASE("avoid sim (RVO) crossing: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(0, 1));
}

TEST_CASE("avoid sim (RVO) door: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(1, 1));
}

TEST_CASE("avoid sim (RVO) both ways: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(2, 1));
}

TEST_CASE("avoid sim (RVO) circle: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(3, 1));
}

TEST_CASE("avoid sim (RVO) lanes: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(4, 1));
}

TEST_CASE("avoid sim (RVO) turns: same seed, same run; never inside a wall; whoever leaves stays out") {
    checkRun(AvoidMethod::Rvo, std::span(kCases).subspan(5, 1));
}

TEST_CASE("door turns: the two groups are never in the door together, and both get their turn") {
    for (const AvoidMethod method : kMethods) {
        INFO(static_cast<int>(method));
        AvoidSimulation sim(sceneScenario(SceneKind::DoorTurns, 300), method);
        std::uint32_t together = 0, turns = 0;
        float open = sim.gate().direction;
        for (std::uint32_t t = 0; t < 4800; ++t) {
            sim.step();
            bool in[2] = {false, false};
            for (std::uint32_t id = 0; id < 300; ++id) {
                const Vec2 p = sim.positions()[id];
                if (sim.present(id) && p.x >= kDoorWallX && p.x < kDoorWallX + 1.0f) {
                    in[sim.scene().agents[id].direction > 0.0f] = true;
                }
            }
            together += in[0] && in[1];
            turns += sim.gate().direction != open;
            open = sim.gate().direction;
        }
        CHECK(together == 0);
        CHECK(turns >= 1);
    }
}

TEST_CASE("avoid: two agents that meet face to face pass without touching (ORCA, RVO)") {
    for (const AvoidMethod method : {AvoidMethod::Orca, AvoidMethod::Rvo}) {
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            AvoidSimulation sim(sceneScenario(SceneKind::Circle, 2, seed), method);
            SceneMetrics m(sim.scene());
            while (sim.tick() < 7200 && sim.presentCount() > 0) {
                sim.step();
                m.add(sim.tick(), sim.positions(), sim.velocities(), sim.finishTicks());
            }
            const SceneReport r = m.report();
            INFO(sim.name() << ", seed " << seed);
            CHECK(r.depthMax < 0.001); // 1 mm
            CHECK(r.finishedShare == 1.0);
            CHECK(r.timeRatioP95 < 1.15);
        }
    }
}

TEST_CASE("scene metrics: overlaps, stuck agents, door flow and travel times on hand-made positions") {
    Scene s;
    s.kind = SceneKind::Door;
    // Ten agents, 1 m apart in y except the first two, that go through the door one every 30 ticks.
    for (std::uint32_t i = 0; i < 10; ++i) {
        SceneAgent a;
        a.start = {15.0f, 5.0f + static_cast<float>(i)};
        a.finish = {32.0f, 0.0f};
        a.pathLength = 15.0f; // 10 s at full speed
        s.agents.push_back(a);
    }
    s.agents[1].start.y = 5.4f; // 0.1 m deep into the first
    SceneMetrics m(s);
    std::vector<Vec2> p;
    for (const SceneAgent& a : s.agents) p.push_back(a.start);
    std::vector<Vec2> v(10, {0.0f, 0.0f});
    v[0] = {0.3f, 0.4f}; // one change of 0.5 m/s, at the first tick
    std::vector<std::uint32_t> finish(10, AvoidSimulation::kNotFinished);
    for (std::uint32_t t = 1; t <= 900; ++t) {
        // From tick 330 on, agent i is through the door at tick 330 + 30 i; all leave at tick 900.
        for (std::uint32_t i = 0; i < 10; ++i) {
            if (t == 330 + 30 * i) p[i].x = 25.0f;
            if (t == 900) finish[i] = 900;
        }
        m.add(t, p, v, finish);
    }
    const SceneReport r = m.report();
    CHECK(r.finishedShare == 1.0);
    CHECK(r.timeRatioP50 == doctest::Approx(1.5));
    // Agents 0 and 1 overlap at every tick but the 30 when only the first is through: 869 pairs over 899 ticks.
    CHECK(r.overlapsPerAgentTick == doctest::Approx(2.0 * 869 / (899.0 * 10)));
    CHECK(r.depthMax == doctest::Approx(0.1).epsilon(0.001));
    CHECK(r.depthP99 == doctest::Approx(0.1).epsilon(0.002));
    CHECK(r.meanAcceleration == doctest::Approx(0.5 * 60 / (899.0 * 10)));
    CHECK(r.doorPassages == 10);
    CHECK(r.doorFlow == doctest::Approx(2.0)); // one every half second
    // Still during the first 5 s, through the door during the next: one period each.
    CHECK(r.stuckEvents == 10);
    CHECK(r.stuckShare == 1.0);
}

TEST_CASE("scene metrics: the overlap counter agrees with every pair tested by hand") {
    std::vector<AgentSnapshot> agents;
    for (std::uint32_t id = 0; id < 400; ++id) {
        agents.push_back({id, {rng::uniform(0.0f, 10.0f, 7, id, 0, 0), rng::uniform(0.0f, 10.0f, 7, id, 0, 1)}, {}});
    }
    std::vector<float> depths;
    for (std::size_t i = 0; i < agents.size(); ++i)
        for (std::size_t j = i + 1; j < agents.size(); ++j) {
            const float d = std::sqrt(lengthSquared(agents[i].position - agents[j].position));
            if (d < 2.0f * kAgentRadius) depths.push_back(2.0f * kAgentRadius - d);
        }
    std::sort(depths.begin(), depths.end());
    OverlapCounter counter;
    counter.add(agents, 10.0f);
    REQUIRE(depths.size() > 100);
    CHECK(counter.perAgentTick() == doctest::Approx(2.0 * static_cast<double>(depths.size()) / 400.0));
    CHECK(counter.depthP99() == doctest::Approx(depths[static_cast<std::size_t>(std::ceil(0.99 * static_cast<double>(depths.size()))) - 1]));
}
