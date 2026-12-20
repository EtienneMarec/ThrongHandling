#pragma once

#include "sim/common/steering.h"
#include "sim/simulation.h"

#include <memory>
#include <vector>

// Step 1: the naive version, the baseline every later step is compared against.
//
// Written the way a first object-oriented version usually is: one heap object per agent behind a virtual
// update(), and every agent looks at every other agent to find its neighbors (O(n^2)). The only care taken is
// what correctness needs: agents read the state of the previous tick (double buffer: update() then commit()),
// and neighbors are summed in ascending id order, so that faster versions can reproduce the exact same state.

namespace throng {

class NaiveAgent {
public:
    NaiveAgent(std::uint32_t id, const steer::AgentState& state) : id_(id), state_(state), next_(state) {}
    virtual ~NaiveAgent() = default;

    // Computes the next state from everyone's current state. Does not change the current state.
    virtual void update(const std::vector<std::unique_ptr<NaiveAgent>>& everyone, float side, std::uint64_t seed,
                        std::uint32_t tick) = 0;

    void commit() { state_ = next_; }
    std::uint32_t id() const { return id_; }
    const steer::AgentState& state() const { return state_; }

protected:
    std::uint32_t id_;
    steer::AgentState state_;
    steer::AgentState next_;
};

class NaiveSimulation final : public Simulation {
public:
    explicit NaiveSimulation(const ScenarioConfig& scenario);

    std::string_view name() const override { return "naive"; }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(agents_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }

private:
    std::uint64_t neighborTests_ = 0;
    std::vector<std::unique_ptr<NaiveAgent>> agents_; // index = id
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint32_t tick_ = 0;
};

} // namespace throng
