#include "sim/city/city_sim.h"
#include "sim/city/lod.h"
#include "sim/nav/astar.h"
#include "sim/nav/city.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace throng;

namespace {

ScenarioConfig cityScenario(std::uint32_t agents, float density, std::uint32_t destinations) {
    ScenarioConfig s;
    s.agentCount = agents;
    s.density = density;
    s.destinations = destinations;
    s.seed = 3;
    return s;
}

// A move from cell a to cell b in one tick is legal if it stays, goes to a side neighbor, or goes to a corner
// neighbor with at least one of the two cells beside the corner open (never between two walls that touch).
bool legalMove(const NavGrid& g, std::uint32_t a, std::uint32_t b) {
    const auto ax = static_cast<std::int64_t>(g.cellX(a)), ay = static_cast<std::int64_t>(g.cellY(a));
    const auto bx = static_cast<std::int64_t>(g.cellX(b)), by = static_cast<std::int64_t>(g.cellY(b));
    const std::int64_t dx = bx - ax, dy = by - ay;
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return false;
    if (dx == 0 || dy == 0) return true;
    return g.walkable(ax + dx, ay) || g.walkable(ax, ay + dy);
}

std::vector<std::uint64_t> run(const ScenarioConfig& s, NavMethod m, std::uint32_t ticks, RunOptions o = {}) {
    CitySimulation sim(s, o, m);
    std::vector<std::uint64_t> out;
    std::vector<AgentSnapshot> snap;
    for (std::uint32_t t = 0; t < ticks; ++t) {
        sim.step();
        sim.snapshot(snap);
        out.push_back(fingerprint(snap));
    }
    return out;
}

} // namespace

TEST_CASE("city sim: agents never stand in a wall and never cross a wall corner (except to respawn)") {
    for (const NavMethod m : {NavMethod::AStar, NavMethod::Hpa, NavMethod::Flow}) {
        CitySimulation sim(cityScenario(3000, 0.25f, 10), RunOptions{}, m);
        const NavGrid& g = *sim.navGrid();
        std::vector<AgentSnapshot> before, after;
        sim.snapshot(before);
        for (const AgentSnapshot& a : before) REQUIRE(g.walkable(g.cellAt(a.position)));
        std::uint32_t inWall = 0, jumpsOverArrivals = 0;
        std::uint64_t arrivals = 0;
        for (std::uint32_t t = 0; t < 1500; ++t) {
            sim.step();
            sim.snapshot(after);
            std::uint64_t jumps = 0;
            for (std::size_t i = 0; i < after.size(); ++i) {
                const std::uint32_t c = g.cellAt(after[i].position);
                if (!g.walkable(c)) ++inWall;
                if (!legalMove(g, g.cellAt(before[i].position), c)) ++jumps;
            }
            // A move that is not one legal step is a respawn: at most one per arrival.
            const std::uint64_t arrived = sim.navStats()->arrivals - arrivals;
            arrivals = sim.navStats()->arrivals;
            if (jumps > arrived) ++jumpsOverArrivals;
            std::swap(before, after);
        }
        CHECK(inWall == 0);
        CHECK(jumpsOverArrivals == 0);
        CHECK(arrivals > 0);
    }
}

TEST_CASE("city sim: with ORCA or mixed, agents never stand in a wall, arrive, and every route given up has its cell") {
    for (const CityAvoidance avoidance : {CityAvoidance::Orca, CityAvoidance::Mixed}) {
        CitySimulation sim(cityScenario(3000, 0.25f, 10), RunOptions{}, NavMethod::Flow, avoidance);
        const NavGrid& g = *sim.navGrid();
        std::vector<AgentSnapshot> snap;
        std::uint32_t inWall = 0;
        for (std::uint32_t t = 0; t < 1500; ++t) {
            sim.step();
            sim.snapshot(snap);
            for (const AgentSnapshot& a : snap) inWall += !g.walkable(g.cellAt(a.position));
        }
        CHECK(inWall == 0);
        CHECK(sim.navStats()->arrivals > 0);
        CHECK(sim.navStats()->stuckCells.size() == sim.navStats()->stuck);
    }
}

TEST_CASE("city sim: level of detail: far agents decide less often and stay out of the walls; a near circle around all changes nothing") {
    const ScenarioConfig s = cityScenario(1500, 0.25f, 10);
    const NavGrid g = city::generate(s.worldSide(), s.seed);
    CitySimulation full(s, RunOptions{1, 3000}, NavMethod::Flow, CityAvoidance::Orca);
    CitySimulation allNear(s, RunOptions{1, 3000, false, {1000.0f, 1000.0f, 1000.0f}}, NavMethod::Flow, CityAvoidance::Orca);
    CitySimulation lod(s, RunOptions{1, 3000, false, {10.0f, 20.0f, 30.0f}}, NavMethod::Flow, CityAvoidance::Orca);
    std::vector<AgentSnapshot> a, b, c;
    for (int t = 0; t < 900; ++t) {
        full.step();
        allNear.step();
        lod.step();
        lod.snapshot(c);
        for (const AgentSnapshot& x : c) REQUIRE(g.walkable(g.cellAt(x.position)));
    }
    full.snapshot(a);
    allNear.snapshot(b);
    CHECK(fingerprint(a) == fingerprint(b));
    CHECK(lod.neighborTests() * 3 < full.neighborTests());
    CHECK(lod.navStats()->arrivals > 100);
    CHECK(lod.navStats()->trips.size() == lod.navStats()->arrivals);
}

TEST_CASE("lod: levels by distance, and agents of one level share the ticks evenly") {
    const Lod l{10.0f, 20.0f, 30.0f};
    const Vec2 camera{50.0f, 50.0f};
    CHECK(lod::levelAt(l, camera, {50.0f, 59.0f}).ticks == 1);
    CHECK(lod::levelAt(l, camera, {50.0f, 61.0f}).ticks == lod::kMiddleTicks);
    CHECK(lod::levelAt(l, camera, {50.0f, 75.0f}).ticks == lod::kFarTicks);
    CHECK_FALSE(lod::levelAt(l, camera, {50.0f, 75.0f}).abstract);
    CHECK(lod::levelAt(l, camera, {50.0f, 85.0f}).abstract);
    CHECK(lod::levelAt(Lod{}, camera, {5000.0f, 0.0f}).ticks == 1);
    const lod::Level far{lod::kFarTicks, false};
    for (std::uint32_t tick = 0; tick < 32; ++tick) {
        std::uint32_t n = 0;
        for (std::uint32_t id = 0; id < 160; ++id) n += far.decides(tick, id);
        CHECK(n == 10);
    }
}

TEST_CASE("city: doorCenters finds the gaps of two cells in a wall, and nothing else") {
    NavGrid g;
    g.reset(12, 9, 1.0f);
    for (std::uint32_t x = 0; x < 12; ++x) g.blocked[g.index(x, 4)] = 1; // a wall across, with three gaps
    for (const std::uint32_t x : {2u, 3u, 5u, 7u, 8u, 9u}) g.blocked[g.index(x, 4)] = 0; // 2, 1 and 3 cells wide
    const std::vector<Vec2> doors = city::doorCenters(g);
    REQUIRE(doors.size() == 1);
    CHECK(doors[0] == Vec2{3.0f, 4.5f});
}

TEST_CASE("city sim: same seed and budget, same run; the path budget changes the run") {
    const ScenarioConfig s = cityScenario(1500, 0.25f, 10);
    for (const NavMethod m : {NavMethod::AStar, NavMethod::Hpa, NavMethod::Flow}) {
        CHECK(run(s, m, 400) == run(s, m, 400));
        CHECK(run(s, m, 400) != run(s, m, 400, RunOptions{1, 500}));
    }
}

TEST_CASE("city sim: every route asked for is served, waits are counted, agents arrive") {
    for (const NavMethod m : {NavMethod::AStar, NavMethod::Hpa, NavMethod::Flow}) {
        for (const std::uint32_t destinations : {1u, 10u, 100u}) {
            CitySimulation sim(cityScenario(1000, 0.1f, destinations), RunOptions{1, 5000}, m);
            for (std::uint32_t t = 0; t < 3000; ++t) sim.step();
            const NavStats& st = *sim.navStats();
            INFO("method " << static_cast<int>(m) << ", destinations " << destinations);
            CHECK(st.served == st.waits.size());
            CHECK(st.requests >= st.served);
            // Requests still open: one per agent at most, and no more than the queue holds (A*) or the agents
            // waiting for a field.
            CHECK(st.requests - st.served <= 1000);
            CHECK(st.work > 0);
            // Each agent asked once at the start; more requests mean agents reached a destination or gave up.
            CHECK(st.requests > 1000 + st.stuck);
            if (m == NavMethod::Flow) CHECK(st.queued == 0); // every field built
        }
    }
}

TEST_CASE("city sim: flow fields are built once per destination, within the budget per tick") {
    const std::uint32_t budget = 2000;
    CitySimulation sim(cityScenario(500, 0.05f, 7), RunOptions{1, budget}, NavMethod::Flow);
    const std::uint64_t cells = sim.navGrid()->walkableCount();
    std::uint64_t last = 0;
    for (std::uint32_t t = 0; t < 2000; ++t) {
        sim.step();
        CHECK(sim.navStats()->work - last <= budget);
        last = sim.navStats()->work;
    }
    CHECK(sim.navStats()->work == 7 * cells); // connected city: each field settles every walkable cell once
}

TEST_CASE("city sim: A* and HPA* never spend more than the budget per tick") {
    const std::uint32_t budget = 3000;
    for (const NavMethod m : {NavMethod::AStar, NavMethod::Hpa}) {
        CitySimulation sim(cityScenario(800, 0.1f, 10), RunOptions{1, budget}, m);
        std::uint64_t last = 0;
        for (std::uint32_t t = 0; t < 1500; ++t) {
            sim.step();
            CHECK(sim.navStats()->work - last <= budget);
            last = sim.navStats()->work;
        }
        CHECK(sim.navStats()->served > 800);
        CHECK((sim.navStats()->setupWork > 0) == (m == NavMethod::Hpa));
    }
}

namespace {

struct Version {
    std::string base;
    bool crowdRoutes = false;
    Lod lod = {};
};

// Same state every tick and same path statistics as the scalar city, for any thread count.
void checkSimdCity(const std::vector<Version>& versions) {
    struct Case {
        std::uint32_t agents;
        float density;
        std::uint32_t destinations;
    };
    // Sparse, crowded (more than 8 neighbors: scalar separation), and an agent count that is not a multiple of 8.
    for (const Case c : {Case{1500, 0.25f, 10}, Case{1203, 1.5f, 3}, Case{5, 0.01f, 1}}) {
        for (const Version& v : versions) {
            const std::string base = v.base;
            const ScenarioConfig s = cityScenario(c.agents, c.density, c.destinations);
            constexpr std::uint32_t kTicks = 700; // past two progress checks
            std::vector<AgentSnapshot> snap;
            auto hashes = [&](Simulation& sim) {
                std::vector<std::uint64_t> out;
                for (std::uint32_t t = 0; t < kTicks; ++t) {
                    sim.step();
                    sim.snapshot(snap);
                    out.push_back(fingerprint(snap));
                }
                return out;
            };
            auto reference = makeSimulation(base, s, RunOptions{1, 3000, v.crowdRoutes, v.lod});
            REQUIRE(reference);
            const std::vector<std::uint64_t> expected = hashes(*reference);
            const NavStats& x = *reference->navStats();
            for (const std::uint32_t threads : {1u, 2u, 6u}) {
                auto sim = makeSimulation(base + "-simd", s, RunOptions{threads, 3000, v.crowdRoutes, v.lod});
                REQUIRE(sim);
                INFO(base << ", " << c.agents << " agents, " << threads << " threads");
                CHECK(hashes(*sim) == expected);
                CHECK(reference->neighborTests() == sim->neighborTests());
                const NavStats& y = *sim->navStats();
                CHECK(x.requests == y.requests);
                CHECK(x.work == y.work);
                CHECK(x.arrivals == y.arrivals);
                CHECK(x.stuck == y.stuck);
                CHECK(x.replans == y.replans);
                CHECK(x.queued == y.queued);
                CHECK(x.waits == y.waits);
            }
        }
    }
}

} // namespace

// In several tests, so that ctest can run them at the same time (tests/CMakeLists.txt).
TEST_CASE("city simd: searches: same state and path statistics as the scalar city, for any thread count") {
    checkSimdCity({{"city-astar"}, {"city-hpa"}});
}

TEST_CASE("city simd: flow fields: same state and path statistics as the scalar city, for any thread count") {
    checkSimdCity({{"city-flow"}, {"city-flow", true}});
}

TEST_CASE("city simd: ORCA: same state and path statistics as the scalar city, for any thread count") {
    checkSimdCity({{"city-flow-orca"}, {"city-flow-orca", true, {5.0f, 12.0f, 25.0f}}});
}

TEST_CASE("city simd: mixed: same state and path statistics as the scalar city, for any thread count") {
    checkSimdCity({{"city-flow-mixed"}, {"city-flow-mixed", true}});
}
