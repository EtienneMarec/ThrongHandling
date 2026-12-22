#include "core/fingerprint.h"
#include "sim/nav/flow_field.h"
#include "sim/village/village_commute.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace throng;
using namespace throng::village;

namespace {

// 1,500 people in the city of 200 m: the doors are shared, and the run is short.
ScenarioConfig smallVillage(std::uint64_t seed) {
    ScenarioConfig s;
    s.agentCount = 1500;
    s.density = 1500.0f / (200.0f * 200.0f);
    s.seed = seed;
    return s;
}

constexpr std::uint32_t kWindow = 1200, kTicks = 18000; // at most: a run ends when everyone has arrived (100 m can be 220 m on foot)
constexpr std::uint32_t kPathBudget = 4000;

bool legalMove(const NavGrid& g, std::uint32_t a, std::uint32_t b) {
    const auto ax = static_cast<std::int64_t>(g.cellX(a)), ay = static_cast<std::int64_t>(g.cellY(a));
    const std::int64_t dx = static_cast<std::int64_t>(g.cellX(b)) - ax, dy = static_cast<std::int64_t>(g.cellY(b)) - ay;
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return false;
    return dx == 0 || dy == 0 || g.walkable(ax + dx, ay) || g.walkable(ax, ay + dy);
}

} // namespace

TEST_CASE("village trips: rooms hold every object, and no wall") {
    for (const std::uint64_t seed : {1ull, 2ull, 3ull, 101ull}) {
        const Village v = village::generate(200.0f, 10000, seed);
        std::vector<std::uint32_t> roomsOf(v.buildings.size(), 0);
        for (const Room& r : v.rooms) {
            ++roomsOf[r.building];
            std::uint32_t walls = 0;
            for (std::uint32_t y = r.y; y < r.y + r.height; ++y)
                for (std::uint32_t x = r.x; x < r.x + r.width; ++x) walls += !v.grid.walkable(x, y);
            CHECK(walls == (v.buildings[r.building].role == Role::Square ? 16 : 0)); // the fountain
        }
        for (std::size_t b = 0; b < v.buildings.size(); ++b) CHECK(roomsOf[b] == (v.buildings[b].role == Role::Square ? 1 : 2));
        std::uint32_t outside = 0;
        for (const SmartObject& o : v.objects)
            outside += o.room >= v.rooms.size() || !v.rooms[o.room].contains(v.grid.cellX(o.cell), v.grid.cellY(o.cell));
        CHECK(outside == 0);
    }
}

TEST_CASE("village trips: a field to several cells leads to the nearest one") {
    NavGrid g;
    g.reset(20, 5, 1.0f);
    nav::FlowField field;
    nav::FlowFieldBuilder builder(g);
    const std::vector<std::uint32_t> ends = {g.index(0, 2), g.index(19, 2), g.index(19, 2)};
    builder.begin(field, ends);
    std::uint64_t used = 0;
    REQUIRE(builder.run(1000, used) == nav::FlowFieldBuilder::Status::Done);
    CHECK(used == 100); // every cell once
    CHECK(field.direction[ends[0]] == nav::kArrived);
    CHECK(field.direction[ends[1]] == nav::kArrived);
    CHECK(nav::directionVector(field.direction[g.index(4, 2)]).x < 0.0f);
    CHECK(nav::directionVector(field.direction[g.index(15, 2)]).x > 0.0f);
}

TEST_CASE("village trips to work: everyone reaches their own object, never through a wall, same bits on 1, 2 and 6 threads") {
    std::vector<std::uint64_t> expected;
    for (const std::uint32_t threads : {1u, 2u, 6u}) {
        CAPTURE(threads);
        RunOptions o;
        o.threads = threads;
        o.pathBudget = kPathBudget;
        CommuteSimulation sim(smallVillage(4), o, true, kWindow);
        const NavGrid& g = *sim.navGrid();
        std::vector<AgentSnapshot> before, after;
        std::vector<std::uint64_t> prints;
        sim.snapshot(before);
        std::uint32_t illegal = 0;
        while (sim.tick() < kTicks && sim.navStats()->arrivals < sim.agentCount()) {
            sim.step();
            sim.snapshot(after);
            prints.push_back(fingerprint(after));
            for (std::size_t i = 0; i < after.size(); ++i) {
                const std::uint32_t cell = g.cellAt(after[i].position);
                illegal += !g.walkable(cell) || !legalMove(g, g.cellAt(before[i].position), cell);
            }
            before.swap(after);
        }
        CHECK(illegal == 0);
        CHECK(sim.navStats()->arrivals == sim.agentCount());
        CHECK(sim.navStats()->trips.size() == sim.agentCount());
        CHECK(sim.walkers().groundCount() == 0);
        std::uint32_t elsewhere = 0;
        for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
            const Vec2 goal = g.center(sim.village().objects[sim.destination(id)].cell);
            elsewhere += lengthSquared(sim.walkers().position(id) - goal) >= kReachRadius * kReachRadius;
        }
        CHECK(elsewhere == 0);
        if (expected.empty()) expected = prints;
        CHECK(prints == expected);
    }
}

TEST_CASE("village trips far away: with levels of detail everyone still arrives, same bits on 1 and 6 threads") {
    std::vector<std::uint64_t> expected;
    for (const std::uint32_t threads : {1u, 6u}) {
        RunOptions o;
        o.threads = threads;
        o.pathBudget = kPathBudget;
        o.lod = {20.0f, 40.0f, 60.0f};
        CommuteSimulation sim(smallVillage(5), o, true, kWindow);
        std::vector<AgentSnapshot> snap;
        std::vector<std::uint64_t> prints;
        while (sim.tick() < kTicks && sim.navStats()->arrivals < sim.agentCount()) {
            sim.step();
            sim.snapshot(snap);
            prints.push_back(fingerprint(snap));
        }
        CHECK(sim.navStats()->arrivals == sim.agentCount());
        if (expected.empty()) expected = prints;
        CHECK(prints == expected);
    }
}
