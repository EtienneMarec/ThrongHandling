#pragma once

#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <memory>
#include <vector>

// Step 2: the naive version with a uniform grid for the neighbor search, and nothing else changed.
//
// Same object model as step 1 (one heap object per agent behind a virtual update(), double buffer), so the
// difference in time is the neighbor search alone. Every tick the grid is rebuilt from the positions by a
// counting sort; each agent then tests only the agents of the 3x3 cells around it. The separation terms it keeps
// are sorted by id before being added, so the sum is bit-identical to the naive one.

namespace throng {

struct NeighborTerm {
    std::uint32_t id;
    Vec2 term;
};

class GridAgent {
public:
    GridAgent(std::uint32_t id, const steer::AgentState& state) : id_(id), state_(state), next_(state) {}
    virtual ~GridAgent() = default;

    // Computes the next state from the current state of the agents in the nearby cells. `scratch` is a reused
    // buffer. Returns the number of candidates tested (distance computed), self included.
    virtual std::uint32_t update(const std::vector<std::unique_ptr<GridAgent>>& everyone, const UniformGrid& grid,
                                 std::vector<NeighborTerm>& scratch, float side, std::uint64_t seed,
                                 std::uint32_t tick) = 0;

    void commit() { state_ = next_; }
    std::uint32_t id() const { return id_; }
    const steer::AgentState& state() const { return state_; }

protected:
    std::uint32_t id_;
    steer::AgentState state_;
    steer::AgentState next_;
};

class GridSimulation final : public Simulation {
public:
    explicit GridSimulation(const ScenarioConfig& scenario);

    std::string_view name() const override { return "grid"; }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(agents_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }

private:
    std::uint64_t neighborTests_ = 0;
    std::vector<std::unique_ptr<GridAgent>> agents_; // index = id
    std::vector<Vec2> positions_;                    // gathered every tick to build the grid
    UniformGrid grid_;
    std::vector<NeighborTerm> scratch_;
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint32_t tick_ = 0;
};

} // namespace throng
