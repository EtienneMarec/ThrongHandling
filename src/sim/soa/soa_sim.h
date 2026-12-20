#pragma once

#include "sim/common/neighbor_sum.h"
#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <vector>

// Step 3: structure of arrays, agents sorted by cell.
//
// Same grid and same arithmetic as step 2; what changes is where the data lives. No object per agent and no
// virtual call: one array per field. Every tick, after the counting sort, all arrays are copied into cell order,
// so the agents of one row of three cells sit next to each other in memory: the neighbor loop reads three
// contiguous runs of positions instead of following a pointer per candidate. The agent id travels with the
// data; it orders the neighbor sum (as in step 2) and keys the random streams, so the state stays bit-identical
// to the naive version.

namespace throng {

// One array per field of steer::AgentState, plus the id. Index = slot, not id.
struct AgentArrays {
    std::vector<Vec2> position;
    std::vector<Vec2> velocity;
    std::vector<Vec2> goal;
    std::vector<Vec2> wander;
    std::vector<std::uint32_t> id;

    void resize(std::size_t n) {
        position.resize(n);
        velocity.resize(n);
        goal.resize(n);
        wander.resize(n);
        id.resize(n);
    }
};

class SoaSimulation final : public Simulation {
public:
    explicit SoaSimulation(const ScenarioConfig& scenario);

    std::string_view name() const override { return "soa"; }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(cur_.id.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }

    // Profile (bench --phases). Wall time of each phase of one tick, in ns.
    struct PhaseNs {
        std::int64_t sort = 0;      // counting sort of the grid
        std::int64_t gather = 0;    // copy of every field into cell order
        std::int64_t search = 0;    // distance tests over the 3 rows, terms kept in a flat buffer
        std::int64_t sum = 0;       // sort of each agent's terms by id, then the sum
        std::int64_t integrate = 0; // steer::integrate and the write of the next state
    };
    // Same computation as step(), split into one pass per phase so that each can be timed. Gives the same state
    // as step() (tested); the split itself costs a little (the terms go through memory between passes).
    PhaseNs stepPhased();
    // Probe, not part of a tick: time of the 2 wander draws per agent that integrate makes every tick.
    std::int64_t timeWanderDraws() const;
    // Probe, not part of a tick: the search loop with the same distance tests, counting in-range neighbors
    // instead of keeping their terms. Search minus this is the cost of keeping the terms. Call after stepPhased.
    std::int64_t timeDistanceTestsOnly() const;

private:
    std::uint64_t neighborTests_ = 0;
    AgentArrays cur_;    // state at the start of the tick, in the cell order of the previous tick
    AgentArrays sorted_; // the same state copied into this tick's cell order; read-only during the update
    UniformGrid grid_;
    std::vector<NeighborTerm> scratch_;
    std::vector<NeighborTerm> terms_;    // stepPhased only: every agent's terms, back to back
    std::vector<std::uint32_t> termEnd_; // stepPhased only: end of agent i's terms in terms_
    std::vector<Vec2> separation_;       // stepPhased only
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint32_t tick_ = 0;
};

} // namespace throng
