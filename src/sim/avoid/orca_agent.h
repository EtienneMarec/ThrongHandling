#pragma once

#include "sim/avoid/orca.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <cstdint>
#include <vector>

// What one agent does with ORCA in a tick, shared by the scenes (avoid_sim.h) and the city (sim/city), however they store
// their agents: find the nearest bodies, build the constraints, solve, turn towards the answer.

namespace throng::orca {

inline constexpr float kBodyRadius = 0.25f;          // m
inline constexpr std::uint32_t kMaxNeighbors = 10;
inline constexpr float kAgentHorizon = 2.0f;         // s
inline constexpr float kWallHorizon = 0.5f;          // s; also the shortest that braking at 3 m/s2 can follow
// m. Two agents walking at each other can touch within kAgentHorizon from 6.5 m, but in a crowd the nearest
// kMaxNeighbors are closer than 4 m anyway: same results on three scenes of four, for less (docs/journal.md).
inline constexpr float kNeighborRadius = 4.0f;

// Memory reused between agents, one per thread, and counts since it was last reset.
struct AgentScratch {
    std::vector<Body> bodies; // nearest neighbors, nearest first
    std::vector<HalfPlane> planes, solver;
    std::uint64_t tested = 0;     // candidates, the agent itself included
    std::uint64_t infeasible = 0; // agents for which no velocity satisfied every constraint
};

// Fills scratch.bodies with the kMaxNeighbors nearest neighbors within kNeighborRadius, nearest first; at the same
// distance the smallest id first, so the result does not depend on the order of the candidates.
// forEachCandidate(f) calls f(j) for each candidate; agents.position(j), .velocity(j) and .id(j) describe it.
template <typename Agents, typename ForEachCandidate>
void findBodies(const Body& self, const Agents& agents, ForEachCandidate&& forEachCandidate, AgentScratch& scratch) {
    struct Near {
        float distance2;
        std::uint32_t id;
        std::uint32_t index;
    };
    const auto before = [](const Near& a, const Near& b) {
        return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.id < b.id;
    };
    Near nearest[kMaxNeighbors];
    std::uint32_t count = 0;
    forEachCandidate([&](std::uint32_t j) {
        ++scratch.tested;
        const float distance2 = lengthSquared(agents.position(j) - self.position);
        if (!(distance2 < kNeighborRadius * kNeighborRadius)) return;
        const Near n{distance2, agents.id(j), j};
        if (n.id == self.id) return;
        if (count == kMaxNeighbors && !before(n, nearest[count - 1])) return;
        std::uint32_t at = count < kMaxNeighbors ? count++ : count - 1;
        for (; at > 0 && before(n, nearest[at - 1]); --at) nearest[at] = nearest[at - 1];
        nearest[at] = n;
    });
    scratch.bodies.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        const Near& n = nearest[i];
        scratch.bodies.push_back({agents.position(n.index), agents.velocity(n.index), n.id});
    }
}

// CityAvoidance::Mixed: an agent with this many bodies this close is in a crowd, where ORCA jams (docs/journal.md).
inline constexpr std::uint32_t kCrowdCount = 6;
inline constexpr float kCrowdRadius = 1.0f; // m
static_assert(kCrowdCount <= kMaxNeighbors && kCrowdRadius <= kNeighborRadius);

// After findBodies.
inline bool crowded(const Body& self, const AgentScratch& scratch) {
    return scratch.bodies.size() >= kCrowdCount &&
           lengthSquared(scratch.bodies[kCrowdCount - 1].position - self.position) < kCrowdRadius * kCrowdRadius;
}

// The velocity ORCA gives an agent that wants `desired` among scratch.bodies and the walls of `grid`. It keeps it for `dt`.
inline Vec2 chooseVelocity(const NavGrid& grid, const Body& self, Vec2 desired, AgentScratch& scratch, float dt = kDt) {
    scratch.planes.clear();
    addWallPlanes(grid, self.position, kBodyRadius, kWallHorizon, steer::kMaxSpeed, scratch.planes);
    const std::size_t walls = scratch.planes.size();
    for (const Body& other : scratch.bodies) {
        scratch.planes.push_back(agentPlane(self, other, 2.0f * kBodyRadius, kAgentHorizon, dt));
    }
    const Solution s = solve(scratch.planes, walls, desired, steer::kMaxSpeed, scratch.solver);
    scratch.infeasible += !s.feasible;
    return s.velocity;
}

// Next velocity towards `chosen`, with the acceleration limit of the steering over `dt`: at most kMaxForce.
inline Vec2 turnTowards(Vec2 velocity, Vec2 chosen, float dt = kDt) {
    return velocity + steer::truncate(chosen - velocity, steer::kMaxForce * dt);
}

} // namespace throng::orca
