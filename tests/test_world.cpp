#include "sim/village/world.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <span>
#include <stdexcept>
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

namespace {

ScenarioConfig smallVillage(std::uint64_t seed) {
    ScenarioConfig each;
    each.agentCount = 900;
    each.density = 900.0f / (200.0f * 200.0f);
    each.seed = seed;
    return each;
}

RunOptions worldOptions(std::uint32_t threads) {
    RunOptions o;
    o.threads = threads;
    o.pathBudget = 3000;
    o.awayDecisionTicks = 120;
    o.lod = {40.0f, 80.0f, 80.0f};
    return o;
}

void step(World& world) {
    world.switchVillages();
    world.step();
}

} // namespace

TEST_CASE("village life saved: a new world goes on with the same bits from any moment, on other threads") {
    // Ticks 0, 1 and 7: the first flow fields are not even built. Then around the first changes of village, seen in a first run.
    std::vector<std::uint32_t> moments = {0, 1, 7, 500, 4999};
    World first(3, smallVillage(7), worldOptions(6), MindKind::Utility, 60.0f);
    while (first.tick() < 3000) {
        const std::uint32_t tick = first.tick();
        if (first.switchVillages() > 0) moments.insert(moments.end(), {tick, tick + 1});
        first.step();
    }
    REQUIRE(moments.size() >= 12);
    std::sort(moments.begin(), moments.end());
    moments.erase(std::unique(moments.begin(), moments.end()), moments.end());

    World world(3, smallVillage(7), worldOptions(2), MindKind::Utility, 60.0f);
    struct Copy {
        std::unique_ptr<World> world;
        std::uint32_t until;
    };
    std::vector<Copy> copies;
    while (world.tick() < 5400) {
        const std::uint32_t tick = world.tick();
        CAPTURE(tick);
        if (std::find(moments.begin(), moments.end(), tick) != moments.end()) {
            const std::uint64_t print = world.stateHash();
            const std::vector<std::uint8_t> save = world.save();
            CHECK(world.stateHash() == print);
            auto copy = std::make_unique<World>(3, smallVillage(7), worldOptions(tick % 2 == 0 ? 1 : 6), MindKind::Utility, 60.0f);
            copy->load(save);
            CHECK(copy->stateHash() == print);
            CHECK((copy->save() == save));
            copies.push_back({std::move(copy), tick + 400});
        }
        step(world);
        if (copies.empty()) continue;
        const std::uint64_t print = world.stateHash();
        for (Copy& c : copies) {
            step(*c.world);
            REQUIRE(c.world->stateHash() == print);
            if (world.tick() == c.until) CHECK((c.world->save() == world.save()));
        }
        std::erase_if(copies, [&](const Copy& c) { return world.tick() >= c.until; });
    }
}

TEST_CASE("village life saved: the world that was saved and the one that was loaded stay the same") {
    World never(3, smallVillage(8), worldOptions(1), MindKind::Utility, 60.0f), saved(3, smallVillage(8), worldOptions(2), MindKind::Utility, 60.0f);
    // Changes hands every 700 ticks: errors would add up.
    bool equal = true;
    for (std::uint32_t tick = 1; tick <= 5600 && equal; ++tick) {
        step(never);
        step(saved);
        equal = never.stateHash() == saved.stateHash();
        CAPTURE(tick);
        CHECK(equal);
        if (tick % 700 == 0) saved.load(saved.save());
    }
}

TEST_CASE("village life saved: a save that is cut, damaged or from elsewhere is refused and changes nothing") {
    World world(2, smallVillage(3), worldOptions(1), MindKind::Utility, 60.0f);
    for (std::uint32_t tick = 0; tick < 300; ++tick) step(world);
    const std::vector<std::uint8_t> save = world.save();
    step(world);
    const std::uint64_t print = world.stateHash();
    const auto refused = [&](World& w, std::span<const std::uint8_t> bytes) {
        const std::uint64_t mine = w.stateHash();
        CHECK_THROWS_AS(w.load(bytes), std::runtime_error);
        CHECK(w.stateHash() == mine);
    };
    for (const std::size_t size : {std::size_t{0}, std::size_t{5}, std::size_t{12}, std::size_t{20}, std::size_t{100}, save.size() / 2, save.size() - 1})
        refused(world, std::span(save).first(size));
    for (const std::size_t at : {std::size_t{0}, std::size_t{9}, std::size_t{13}, std::size_t{30}, save.size() / 2, save.size() - 1}) {
        std::vector<std::uint8_t> wrong = save;
        wrong[at] ^= 0x10;
        refused(world, wrong);
    }
    std::vector<std::uint8_t> longer = save;
    longer.push_back(0);
    refused(world, longer);
    CHECK(world.stateHash() == print);

    World seed(2, smallVillage(4), worldOptions(1), MindKind::Utility, 60.0f), count(3, smallVillage(3), worldOptions(1), MindKind::Utility, 60.0f);
    refused(seed, save);
    refused(count, save);
    RunOptions o = worldOptions(1);
    o.awayDecisionTicks = 60;
    World options(2, smallVillage(3), o, MindKind::Utility, 60.0f);
    refused(options, save);
}
