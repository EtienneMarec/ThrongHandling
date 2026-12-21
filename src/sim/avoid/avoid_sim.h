#pragma once

#include "sim/avoid/scene.h"
#include "sim/common/neighbor_sum.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <vector>

// Step 6: one scene (sim/avoid/scene.h) and one avoidance method. Every method gets the same desired velocity, speed
// and acceleration limits, and walls; it only decides how the neighbors change the velocity. Single-thread scalar.
//
// avoid-separation: the steering of step 5 (separation with "keep right"), which knows nothing of the agents' radius.

namespace throng {

class AvoidSimulation final : public Simulation {
public:
    static constexpr std::uint32_t kNotFinished = 0xFFFFFFFFu;

    explicit AvoidSimulation(const ScenarioConfig& scenario);

    std::string_view name() const override { return "avoid-separation"; }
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
    const std::vector<std::uint32_t>& finishTicks() const { return finishTick_; } // by id, or kNotFinished
    std::uint32_t presentCount() const { return static_cast<std::uint32_t>(present_.size()); }

private:
    Scene scene_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;
    std::vector<Vec2> position_, velocity_;  // by id; an agent that left keeps its last position, at rest
    std::vector<std::uint32_t> finishTick_;  // by id
    std::vector<std::uint32_t> present_;     // ids still in the scene, ascending
    std::vector<Vec2> presentPosition_;      // their positions at the start of the tick, same order
    UniformGrid neighbors_;                  // over presentPosition_
    std::vector<NeighborTerm> terms_;
};

} // namespace throng
