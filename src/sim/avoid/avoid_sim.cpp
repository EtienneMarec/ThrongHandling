#include "sim/avoid/avoid_sim.h"

#include "sim/common/steering.h"
#include "sim/nav/walls.h"

#include <algorithm>

namespace throng {

AvoidSimulation::AvoidSimulation(const ScenarioConfig& scenario)
    : scene_(makeScene(scenario.scene, scenario.agentCount, scenario.seed)) {
    side_ = static_cast<float>(std::max(scene_.grid.width, scene_.grid.height)) * scene_.grid.cellSize;
    for (std::uint32_t id = 0; id < scene_.agents.size(); ++id) {
        position_.push_back(scene_.agents[id].start);
        present_.push_back(id);
    }
    velocity_.assign(position_.size(), {0.0f, 0.0f});
    finishTick_.assign(position_.size(), kNotFinished);
}

void AvoidSimulation::step() {
    using namespace steer;
    presentPosition_.resize(present_.size());
    for (std::size_t k = 0; k < present_.size(); ++k) presentPosition_[k] = position_[present_[k]];
    neighbors_.build(presentPosition_, side_, kNeighborRadius);

    ++tick_;
    std::size_t kept = 0;
    for (std::size_t k = 0; k < present_.size(); ++k) {
        const std::uint32_t id = present_[k];
        const Vec2 self = presentPosition_[k];
        terms_.clear();
        neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
            neighborTests_ += cell.size();
            for (const std::uint32_t j : cell) {
                Vec2 term;
                if (separationTerm(self, presentPosition_[j], term)) terms_.push_back({j, term});
            }
        });
        const Vec2 desired = scene_.desiredVelocity(scene_.agents[id], self);
        // present_ is ascending, so index order is id order.
        const Vec2 push = keepRight(sumInIdOrder(terms_), desired);
        Vec2 velocity = steerVelocity(velocity_[id], desired, push);
        position_[id] = moveWithWalls(scene_.grid, self, self + velocity * kDt, velocity);
        velocity_[id] = velocity;
        if (scene_.finished(scene_.agents[id], position_[id])) {
            finishTick_[id] = tick_;
            velocity_[id] = {0.0f, 0.0f};
        } else {
            present_[kept++] = id;
        }
    }
    present_.resize(kept);
}

void AvoidSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(position_.size());
    for (std::uint32_t id = 0; id < position_.size(); ++id) out[id] = {id, position_[id], velocity_[id]};
}

} // namespace throng
