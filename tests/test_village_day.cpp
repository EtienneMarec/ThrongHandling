#include "sim/village/mind.h"
#include "sim/village/village_sim.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace throng;
using namespace throng::village;

namespace {

ScenarioConfig smallVillage(std::uint64_t seed) {
    ScenarioConfig s;
    s.agentCount = 900;
    s.density = 900.0f / (200.0f * 200.0f);
    s.seed = seed;
    return s;
}

const std::vector<Candidate> kPlaces = {{0, Action::Sleep, 10.0f, 0.002f}, {1, Action::Work, 20.0f, 0.002f},
                                        {2, Action::Eat, 9.0f, 0.03f},     {3, Action::Eat, 2.0f, 0.03f},
                                        {4, Action::Meet, 5.0f, 0.01f}};

// Works from 8:00.
Situation at(std::uint32_t hour, std::uint32_t minute, Needs needs, Action action = Action::Idle, std::uint32_t object = kNone) {
    Situation s;
    s.needs = needs;
    s.minute = hour * 60 + minute;
    s.workStart = 480;
    s.action = action;
    s.object = object;
    s.arrived = object != kNone;
    s.candidates = kPlaces;
    return s;
}

} // namespace

TEST_CASE("village day: working hours, with a break, also across midnight") {
    CHECK_FALSE(onShift(479, 480));
    CHECK(onShift(480, 480));
    CHECK(onShift(719, 480));
    CHECK_FALSE(onShift(720, 480));
    CHECK_FALSE(onShift(779, 480));
    CHECK(onShift(780, 480));
    CHECK(onShift(1019, 480));
    CHECK_FALSE(onShift(1020, 480));
    CHECK(onShift(30, 1400));
    CHECK(minutesUntil(1430, 10) == 20);
}

TEST_CASE("village day: the three architectures agree on what is plain") {
    for (const MindKind mind : {MindKind::StateMachine, MindKind::BehaviorTree, MindKind::Utility}) {
        CAPTURE(mindName(mind));
        const auto next = [&](const Situation& s) { return decide(mind, s); };
        // Work on time, trip included, whatever it was doing; not before.
        CHECK(next(at(9, 0, {1.0f, 1.0f, 1.0f})).object == 1);
        CHECK(next(at(7, 40, {1.0f, 1.0f, 1.0f}, Action::Meet, 4)).object == 1);
        CHECK(next(at(7, 0, {1.0f, 1.0f, 1.0f}, Action::Meet, 4)).object == 4);
        CHECK(next(at(9, 0, {0.3f, 1.0f, 1.0f}, Action::Work, 1)).object == 1);
        CHECK(next(at(9, 0, {0.02f, 1.0f, 1.0f}, Action::Work, 1)).action == Action::Eat);
        // A meal in the break, at the nearest counter, and to the end.
        CHECK(next(at(12, 0, {0.3f, 1.0f, 1.0f}, Action::Work, 1)).object == 3);
        CHECK(next(at(12, 20, {0.8f, 1.0f, 1.0f}, Action::Eat, 2)).object == 2);
        // The evening, the night, the morning.
        CHECK(next(at(18, 0, {0.9f, 0.4f, 0.5f})).action == Action::Meet);
        CHECK(next(at(22, 30, {0.9f, 0.05f, 0.7f}, Action::Meet, 4)).action == Action::Sleep);
        CHECK(next(at(3, 0, {0.4f, 0.6f, 0.5f}, Action::Sleep, 0)).object == 0);
        CHECK(next(at(6, 0, {0.3f, 1.0f, 0.9f}, Action::Sleep, 0)).action == Action::Eat);
        // Nothing has room: it waits.
        Situation none = at(18, 0, {0.4f, 0.9f, 0.5f});
        none.candidates = {};
        CHECK(next(none).object == kNone);
    }
}

TEST_CASE("village day: the random control only chooses between two actions, among all the places") {
    Situation s = at(9, 0, {1.0f, 1.0f, 1.0f}, Action::Eat, 2);
    s.usedMinutes = 29;
    CHECK(decideRandom(s).object == 2);
    s.usedMinutes = 30;
    std::vector<int> chosen(kPlaces.size(), 0);
    for (std::uint32_t i = 0; i < 1000; ++i) {
        s.random = std::uint64_t{i * 4294967u} << 32;
        ++chosen[decideRandom(s).object];
    }
    CHECK(*std::min_element(chosen.begin(), chosen.end()) > 150);
}

TEST_CASE("village life: no conflict at any tick, every minute accounted for, same bits on 1, 2 and 6 threads") {
    std::vector<std::uint64_t> expected;
    for (const std::uint32_t threads : {1u, 2u, 6u}) {
        CAPTURE(threads);
        RunOptions o;
        o.threads = threads;
        o.pathBudget = 3000;
        VillageSimulation sim(smallVillage(4), o, MindKind::StateMachine);
        constexpr std::uint32_t kTicks = 200 * kTicksPerMinute; // until 7:20
        std::vector<std::uint64_t> prints;
        std::uint32_t conflicts = 0, disagree = 0;
        sim.startCount();
        for (std::uint32_t t = 0; t < kTicks; ++t) {
            sim.step();
            conflicts += sim.reservations().check() != "";
            for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
                const Holding& h = sim.reservations().holding(id);
                disagree += h.any() != (sim.action(id) != Action::Idle) || h.inUse() == sim.walkers().onGround(id);
            }
            if (t % 8 == 0) prints.push_back(sim.stateHash());
        }
        CHECK(conflicts == 0);
        CHECK(disagree == 0);
        sim.endCount();
        std::uint32_t wrong = 0;
        std::uint64_t eating = 0, walking = 0;
        for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
            const DayLog& l = sim.log(id);
            wrong += l.asleep + l.working + l.eating + l.meeting + l.walking + l.idle != kTicks;
            eating += l.eating;
            walking += l.walking;
        }
        CHECK(wrong == 0);
        CHECK(eating > 0);
        CHECK(walking > 0);
        CHECK(sim.decisions() >= std::uint64_t{sim.agentCount()} * (kTicks / kDecisionTicks));
        if (expected.empty()) expected = prints;
        CHECK(prints == expected);
    }
}
