#include "core/fingerprint.h"
#include "sim/city/stroll_sim.h"
#include "sim/nav/city.h"
#include "sim/nav/follow_path.h"
#include "sim/nav/walls.h"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <vector>

using namespace throng;

namespace {

ScenarioConfig streets(std::uint32_t people = 800) {
    ScenarioConfig c;
    c.agentCount = people;
    c.density = 0.05f;
    c.destinations = 30;
    c.seed = 11;
    return c;
}

std::unique_ptr<StrollSimulation> make(Stroll how, std::uint32_t threads = 2) {
    RunOptions o;
    o.threads = threads;
    return std::make_unique<StrollSimulation>(streets(), o, how);
}

} // namespace

TEST_CASE("stroll: every version gives the same bits on 1, 2 and 6 threads, and nobody walks into a wall") {
    for (std::size_t k = 0; k < kStrollNames.size(); ++k) {
        CAPTURE(kStrollNames[k]);
        const auto how = static_cast<Stroll>(k);
        const auto one = make(how, 1), two = make(how, 2), six = make(how, 6);
        std::vector<AgentSnapshot> a, b, c;
        for (int t = 0; t < 1800; ++t) {
            one->step();
            two->step();
            six->step();
            if (t % 20 != 0) continue;
            one->snapshot(a);
            two->snapshot(b);
            six->snapshot(c);
            REQUIRE(fingerprint(a) == fingerprint(b));
            REQUIRE(fingerprint(a) == fingerprint(c));
            for (const AgentSnapshot& s : a) REQUIRE(isOpen(*one->navGrid(), s.position));
        }
    }
}

TEST_CASE("stroll: people get somewhere, and only the versions that search ask for searches") {
    for (std::size_t k = 0; k < kStrollNames.size(); ++k) {
        CAPTURE(kStrollNames[k]);
        const auto how = static_cast<Stroll>(k);
        const auto sim = make(how);
        std::vector<Vec2> start;
        for (std::uint32_t id = 0; id < sim->agentCount(); ++id) start.push_back(sim->position(id));
        for (int t = 0; t < 3600; ++t) sim->step();
        std::uint32_t moved = 0;
        for (std::uint32_t id = 0; id < sim->agentCount(); ++id) moved += lengthSquared(sim->position(id) - start[id]) > 100.0f;
        CHECK(moved > sim->agentCount() * 8 / 10);
        if (how == Stroll::Streets) {
            CHECK(sim->navStats()->arrivals == 0);
        } else {
            CHECK(sim->navStats()->arrivals > 20);
        }
        const bool searches = how != Stroll::Streets && how != Stroll::Fields && how != Stroll::Hops;
        CHECK((sim->navStats()->requests > 0) == searches);
    }
}

TEST_CASE("stroll: groups stay together") {
    const auto sim = make(Stroll::Groups);
    std::uint64_t members = 0, close = 0;
    for (int t = 0; t < 3600; ++t) {
        sim->step();
        if (t < 600) continue;
        for (std::uint32_t id = 0; id < sim->agentCount(); ++id) {
            if (!sim->isMember(id)) continue;
            ++members;
            close += lengthSquared(sim->position(id) - sim->position(sim->leader(id))) <= 25.0f;
        }
    }
    CHECK(members > 0);
    CHECK(close > members * 9 / 10);
}

TEST_CASE("stroll: the streets around a place") {
    const auto sim = make(Stroll::Streets);
    const StreetGraph graph(*sim->navGrid());
    CHECK(graph.side() >= 3);
    CHECK(graph.center(0).x == doctest::Approx(3.5f));
    CHECK(graph.center(1).x == doctest::Approx(39.5f));
    const auto along = graph.ends({20.0f, 3.0f}), up = graph.ends({38.0f, 50.0f}), crossing = graph.ends({38.0f, 38.0f});
    CHECK((along[0] == 0 && along[1] == 1));
    CHECK((up[0] == graph.side() + 1 && up[1] == 2 * graph.side() + 1));
    CHECK((crossing[0] == graph.side() + 1 && crossing[1] == crossing[0]));
    // From anywhere, they are in sight.
    const NavGrid& grid = *sim->navGrid();
    for (std::uint32_t c = 0; c < grid.blocked.size(); ++c) {
        if (!grid.walkable(c)) continue;
        for (const std::uint32_t end : graph.ends(grid.center(c))) REQUIRE(nav::clearLine(grid, grid.center(c), graph.center(end)));
    }
}
