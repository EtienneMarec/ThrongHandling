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

private:
    std::uint64_t neighborTests_ = 0;
    AgentArrays cur_;    // state at the start of the tick, in the cell order of the previous tick
    AgentArrays sorted_; // the same state copied into this tick's cell order; read-only during the update
    UniformGrid grid_;
    std::vector<NeighborTerm> scratch_;
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint32_t tick_ = 0;
};

} // namespace throng
