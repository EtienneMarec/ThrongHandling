#include "sim/nav/follow_path.h"
#include "sim/village/perception.h"
#include "sim/village/talk_events.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <vector>

using namespace throng;
using namespace throng::village;

namespace {

// Ten in the morning.
std::unique_ptr<VillageSimulation> smallVillage() {
    ScenarioConfig scenario;
    scenario.agentCount = 900;
    scenario.density = 900.0f / (200.0f * 200.0f);
    scenario.seed = 7;
    RunOptions o;
    o.threads = 2;
    auto village = std::make_unique<VillageSimulation>(scenario, o, MindKind::Utility);
    village->setAway(true);
    while (village->tick() < 6 * 60 * kTicksPerMinute - 600) village->step();
    village->setAway(false);
    while (village->tick() < 6 * 60 * kTicksPerMinute) village->step();
    return village;
}

} // namespace

TEST_CASE("perception: same bits on 1, 2 and 6 threads, never over the budget, nobody sees through a wall") {
    const auto village = smallVillage();
    const std::uint32_t thieves = 60, budget = 40;
    std::vector<std::unique_ptr<JobSystem>> jobs;
    std::vector<std::unique_ptr<Perception>> senses;
    for (const std::uint32_t threads : {1u, 2u, 6u}) {
        jobs.push_back(std::make_unique<JobSystem>(threads));
        senses.push_back(std::make_unique<Perception>(*village, *jobs.back(), 7, SenseOptions{thieves, budget, SenseOrder::Deadline}));
    }
    Headings headings(*village);
    std::uint32_t noticed = 0, full = 0;
    for (int t = 0; t < 1200; ++t) {
        village->step();
        for (std::uint32_t id = 0; id < village->agentCount(); ++id) headings.update(id);
        for (const auto& s : senses) s->step({100.0f, 100.0f});
        REQUIRE(senses[1]->stateHash() == senses[0]->stateHash());
        REQUIRE(senses[2]->stateHash() == senses[0]->stateHash());
        REQUIRE(senses[0]->rays() <= budget);
        full += senses[0]->waiting() > 0;
        for (const Perception::Notice& n : senses[0]->noticed()) {
            const Vec2 at = village->walkers().position(senses[0]->thieves()[n.thief]), from = village->walkers().position(n.viewer);
            REQUIRE(inView(headings[n.viewer], at - from));
            REQUIRE(nav::clearLine(village->village().grid, from, at));
            ++noticed;
        }
    }
    CHECK(noticed > 100);
    CHECK(full > 0); // or the budget has not been tried
}

TEST_CASE("perception: without a budget, everybody notices at once and remembers for ten seconds") {
    const auto village = smallVillage();
    JobSystem jobs(2);
    Perception sense(*village, jobs, 7, {20, 0, SenseOrder::Everything});
    std::vector<std::uint32_t> last(std::size_t{20} * village->agentCount(), 0);
    Headings headings(*village);
    for (int t = 0; t < 900; ++t) {
        village->step();
        sense.step({});
        const std::uint32_t now = village->tick();
        for (std::uint32_t id = 0; id < village->agentCount(); ++id) headings.update(id);
        for (const Perception::Notice& n : sense.noticed()) {
            std::uint32_t& before = last[std::size_t{n.thief} * village->agentCount() + n.viewer];
            REQUIRE((before == 0 || now - before >= kRememberTicks));
            before = now;
        }
        for (std::uint32_t k = 0; k < sense.thieves().size(); ++k) {
            const Vec2 at = village->walkers().position(sense.thieves()[k]);
            for (std::uint32_t id = 0; id < village->agentCount(); ++id) {
                const Vec2 from = village->walkers().position(id);
                if (id == sense.thieves()[k] || !awake(*village, id) || !inView(headings[id], at - from) || !nav::clearLine(village->village().grid, from, at)) continue;
                const std::uint32_t before = last[std::size_t{k} * village->agentCount() + id];
                REQUIRE(before != 0);
                REQUIRE(now - before < kRememberTicks);
            }
        }
    }
}

TEST_CASE("perception: a wall between two people who have not moved is still there") {
    const auto village = smallVillage();
    JobSystem jobs(2);
    Perception always(*village, jobs, 7, {60, 0, SenseOrder::Everything, false}), once(*village, jobs, 7, {60, 0, SenseOrder::Everything, true});
    std::uint64_t rays = 0, fewer = 0;
    for (int t = 0; t < 900; ++t) {
        village->step();
        always.step({});
        once.step({});
        REQUIRE(once.noticed().size() == always.noticed().size());
        for (std::size_t i = 0; i < once.noticed().size(); ++i) {
            REQUIRE(once.noticed()[i].thief == always.noticed()[i].thief);
            REQUIRE(once.noticed()[i].viewer == always.noticed()[i].viewer);
        }
        rays += always.rays();
        fewer += once.rays();
    }
    CHECK(fewer < rays);
}

TEST_CASE("perception: what is in view") {
    CHECK(inView({1.0f, 0.0f}, {5.0f, 0.0f}));
    CHECK(inView({0.2f, 0.0f}, {5.0f, 8.0f}));        // 58 degrees, whatever the speed
    CHECK_FALSE(inView({1.0f, 0.0f}, {5.0f, 9.0f}));  // 61 degrees
    CHECK_FALSE(inView({1.0f, 0.0f}, {-5.0f, 0.0f})); // behind
    CHECK_FALSE(inView({1.0f, 0.0f}, {20.1f, 0.0f})); // too far
}

TEST_CASE("perception: thieves are different people, in ascending id") {
    const std::vector<std::uint32_t> thieves = pickThieves(3, 100, 30);
    CHECK(thieves.size() == 30);
    CHECK(std::adjacent_find(thieves.begin(), thieves.end(), [](std::uint32_t a, std::uint32_t b) { return a >= b; }) == thieves.end());
    CHECK(thieves.back() < 100);
    CHECK(pickThieves(3, 5, 30).size() == 5);
}
