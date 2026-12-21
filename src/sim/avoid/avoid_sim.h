#pragma once

#include "sim/avoid/orca.h"
#include "sim/avoid/scene.h"
#include "sim/common/neighbor_sum.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <vector>

// Step 6: one scene (sim/avoid/scene.h) and one avoidance method. Every method gets the same desired velocity, speed
// and acceleration limits, and walls; it only decides how the neighbors change the velocity. Single-thread scalar.
//
// avoid-separation: the steering of step 5 (separation with "keep right"), which knows nothing of the agents' radius.
// avoid-orca: sim/avoid/orca.h with the kMaxNeighbors nearest neighbors. The agent then turns its velocity into the one
// ORCA gives as fast as its acceleration allows, so the paper's guarantee of no collision does not hold exactly.
// avoid-rvo: sim/avoid/rvo.h, with the same neighbors, wall constraints and acceleration limit as avoid-orca.

namespace throng {

enum class AvoidMethod { Separation, Orca, Rvo };

class AvoidSimulation final : public Simulation {
public:
    static constexpr std::uint32_t kNotFinished = 0xFFFFFFFFu;

    static constexpr std::uint32_t kMaxNeighbors = 10;
    static constexpr float kAgentHorizon = 2.0f;        // s
    static constexpr float kWallHorizon = 0.5f;         // s; also the shortest that braking at 3 m/s2 can follow
    // m. Two agents walking at each other can touch within kAgentHorizon from 6.5 m, but in a crowd the nearest
    // kMaxNeighbors are closer than 4 m anyway: same results on three scenes of four, for less (docs/journal.md).
    static constexpr float kBodyNeighborRadius = 4.0f;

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
    std::uint64_t neighborTests() const override { return neighborTests_; }
    const NavGrid* navGrid() const override { return &scene_.grid; }
    bool present(std::uint32_t id) const override { return finishTick_[id] == kNotFinished; }

    const Scene& scene() const { return scene_; }
    const std::vector<Vec2>& positions() const { return position_; }           // by id
    const std::vector<Vec2>& velocities() const { return velocity_; }          // by id
    const std::vector<std::uint32_t>& finishTicks() const { return finishTick_; } // by id, or kNotFinished
    const DoorGate& gate() const { return gate_; }
    std::uint32_t presentCount() const { return static_cast<std::uint32_t>(present_.size()); }
    // ORCA: agent-ticks where no velocity satisfied every constraint, since construction.
    std::uint64_t infeasible() const { return infeasible_; }

private:
    struct Near {
        float distance2;
        std::uint32_t index; // into present_, so ascending index is ascending id
    };

    // Next velocity of the k-th present agent, before the walls stop it.
    Vec2 separationVelocity(std::size_t k, Vec2 desired);
    // ORCA and RVO: fills bodies_ and planes_ (walls), picks a velocity, turns towards it.
    Vec2 bodyVelocity(std::size_t k, Vec2 desired, const NavGrid& walls);

    AvoidMethod method_;
    std::uint64_t seed_ = 0;
    Scene scene_;
    DoorGate gate_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;
    std::uint64_t infeasible_ = 0;
    std::vector<Vec2> position_, velocity_;  // by id; an agent that left keeps its last position, at rest
    std::vector<std::uint32_t> finishTick_;  // by id
    std::vector<std::uint32_t> present_;     // ids still in the scene, ascending
    std::vector<Vec2> presentPosition_, presentVelocity_; // their state at the start of the tick, same order
    UniformGrid neighbors_;                  // over presentPosition_
    std::vector<NeighborTerm> terms_;
    std::vector<orca::HalfPlane> planes_, scratch_;
    std::vector<orca::Body> bodies_; // nearest neighbors, nearest first
};

} // namespace throng
