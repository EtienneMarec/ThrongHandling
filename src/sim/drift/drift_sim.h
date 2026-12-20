#pragma once

#include "sim/simulation.h"

#include <vector>

// Step 0 placeholder: agents move in a straight line and bounce off the world borders.
// It exists to test the bench, the fingerprint and the viewer before any behavior is written.
// It is not a baseline for the optimization steps (step 1's naive version is).

namespace throng {

class DriftSimulation final : public Simulation {
public:
    explicit DriftSimulation(const ScenarioConfig& scenario);

    std::string_view name() const override { return "drift"; }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(positions_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;

private:
    std::vector<Vec2> positions_;
    std::vector<Vec2> velocities_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
};

} // namespace throng
