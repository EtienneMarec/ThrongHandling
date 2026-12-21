#pragma once

#include "sim/avoid/orca_agent.h"
#include "sim/avoid/scene.h"
#include "sim/common/neighbor_sum.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <vector>

// Step 6: one scene (sim/avoid/scene.h) and one avoidance method. Every method gets the same desired velocity, speed
// and acceleration limits, and walls; it only decides how the neighbors change the velocity. Single-thread scalar.
//
// avoid-separation: the steering of step 5 (separation with "keep right"), which knows nothing of the agents' radius.
// avoid-orca: sim/avoid/orca_agent.h, with the orca::kMaxNeighbors nearest neighbors. The agent then turns its velocity into the one
// ORCA gives as fast as its acceleration allows, so the paper's guarantee of no collision does not hold exactly.
// avoid-rvo: sim/avoid/rvo.h, with the same neighbors, wall constraints and acceleration limit as avoid-orca.

namespace throng {

enum class AvoidMethod { Separation, Orca, Rvo };

class AvoidSimulation final : public Simulation {
public:
    static constexpr std::uint32_t kNotFinished = 0xFFFFFFFFu;

    AvoidSimulation(const ScenarioConfig& scenario, AvoidMethod method);

    std::string_view name() const override {
        return method_ == AvoidMethod::Orca  ? "avoid-orca"
               : method_ == AvoidMethod::Rvo ? "avoid-rvo"
                                             : "avoid-separation";
    }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(position_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_ + body_.tested; }
    const NavGrid* navGrid() const override { return &scene_.grid; }
    bool present(std::uint32_t id) const override { return finishTick_[id] == kNotFinished; }

    const Scene& scene() const { return scene_; }
    const std::vector<Vec2>& positions() const { return position_; }           // by id
    const std::vector<Vec2>& velocities() const { return velocity_; }          // by id
    const std::vector<std::uint32_t>& finishTicks() const { return finishTick_; } // by id, or kNotFinished
    const DoorGate& gate() const { return gate_; }
    std::uint32_t presentCount() const { return static_cast<std::uint32_t>(present_.size()); }
    // ORCA: agent-ticks where no velocity satisfied every constraint, since construction.
    std::uint64_t infeasible() const { return body_.infeasible; }

private:
    // Next velocity of the k-th present agent, before the walls stop it.
    Vec2 separationVelocity(std::size_t k, Vec2 desired);
    // ORCA and RVO: finds the neighbors, picks a velocity, turns towards it.
    Vec2 bodyVelocity(std::size_t k, Vec2 desired, const NavGrid& walls);

    AvoidMethod method_;
    std::uint64_t seed_ = 0;
    Scene scene_;
    DoorGate gate_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;
    std::vector<Vec2> position_, velocity_;  // by id; an agent that left keeps its last position, at rest
    std::vector<std::uint32_t> finishTick_;  // by id
    std::vector<std::uint32_t> present_;     // ids still in the scene, ascending
    std::vector<Vec2> presentPosition_, presentVelocity_; // their state at the start of the tick, same order
    UniformGrid neighbors_;                  // over presentPosition_
    std::vector<NeighborTerm> terms_;
    orca::AgentScratch body_; // ORCA and RVO
};

} // namespace throng
