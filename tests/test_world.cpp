#include "sim/village/world.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace throng;
using namespace throng::village;

TEST_CASE("village life in several villages: one has bodies at most, everyone is visited, same bits on 1, 2 and 6 threads") {
    ScenarioConfig each;
    each.agentCount = 900;
    each.density = 900.0f / (200.0f * 200.0f);
    each.seed = 7;
    std::vector<std::uint64_t> expected;
    for (const std::uint32_t threads : {1u, 2u, 6u}) {
        CAPTURE(threads);
        RunOptions o;
        o.threads = threads;
        o.pathBudget = 3000;
        o.awayDecisionTicks = 120;
        o.lod = {40.0f, 80.0f, 80.0f};
        World world(3, each, o, MindKind::Utility, 60.0f);
        std::vector<std::uint64_t> prints;
        std::vector<std::uint32_t> visits(world.villageCount(), 0);
        std::uint32_t changes = 0, tooMany = 0, unseen = 0;
        while (world.tick() < 6000) { // about three loops
            changes += world.switchVillages();
            std::uint32_t bodies = 0;
            for (std::uint32_t v = 0; v < world.villageCount(); ++v) {
                const bool here = !world.village(v).away();
                bodies += here;
                visits[v] += here && world.distance(v) == 0.0f;
                unseen += !here && world.distance(v) < kNearDistance; // nobody appears in front of the player
            }
            tooMany += bodies > 1;
            world.step();
            if (world.tick() % 50 == 0) prints.push_back(world.stateHash());
        }
        CHECK(tooMany == 0);
        CHECK(unseen == 0);
        CHECK(changes >= 15);
        CHECK(*std::min_element(visits.begin(), visits.end()) > 100);
        for (std::uint32_t v = 0; v < world.villageCount(); ++v) CHECK(world.village(v).reservations().check() == "");
        if (expected.empty()) expected = prints;
        CHECK(prints == expected);
    }
}
