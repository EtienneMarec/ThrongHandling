#include "sim/avoid/avoid_sim.h"

#include "sim/avoid/rvo.h"
#include "sim/common/steering.h"
#include "sim/nav/walls.h"

#include <algorithm>

namespace throng {

AvoidSimulation::AvoidSimulation(const ScenarioConfig& scenario, AvoidMethod method)
    : method_(method), seed_(scenario.seed), scene_(makeScene(scenario.scene, scenario.agentCount, scenario.seed)) {
    side_ = static_cast<float>(std::max(scene_.grid.width, scene_.grid.height)) * scene_.grid.cellSize;
    for (std::uint32_t id = 0; id < scene_.agents.size(); ++id) {
        position_.push_back(scene_.agents[id].start);
        present_.push_back(id);
    }
    velocity_.assign(position_.size(), {0.0f, 0.0f});
    finishTick_.assign(position_.size(), kNotFinished);
}

Vec2 AvoidSimulation::separationVelocity(std::size_t k, Vec2 desired) {
    using namespace steer;
    const Vec2 self = presentPosition_[k];
    terms_.clear();
    neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
        neighborTests_ += cell.size();
        for (const std::uint32_t j : cell) {
            Vec2 term;
            if (separationTerm(self, presentPosition_[j], term)) terms_.push_back({j, term});
        }
    });
    // present_ is ascending, so index order is id order.
    return steerVelocity(presentVelocity_[k], desired, keepRight(sumInIdOrder(terms_), desired));
}

Vec2 AvoidSimulation::bodyVelocity(std::size_t k, Vec2 desired, const NavGrid& walls) {
    const Vec2 self = presentPosition_[k];
    // The nearest neighbors, nearest first; at the same distance, the smallest id first.
    Near nearest[kMaxNeighbors];
    std::uint32_t count = 0;
    neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
        neighborTests_ += cell.size();
        for (const std::uint32_t j : cell) {
            if (j == k) continue;
            const Near n{lengthSquared(presentPosition_[j] - self), j};
            const auto before = [](const Near& a, const Near& b) {
                return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.index < b.index;
            };
            if (!(n.distance2 < kBodyNeighborRadius * kBodyNeighborRadius)) continue;
            if (count == kMaxNeighbors && !before(n, nearest[count - 1])) continue;
            std::uint32_t at = count < kMaxNeighbors ? count++ : count - 1;
            for (; at > 0 && before(n, nearest[at - 1]); --at) nearest[at] = nearest[at - 1];
            nearest[at] = n;
        }
    });

    bodies_.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t j = nearest[i].index;
        bodies_.push_back({presentPosition_[j], presentVelocity_[j], present_[j]});
    }
    planes_.clear();
    orca::addWallPlanes(walls, self, kAgentRadius, kWallHorizon, steer::kMaxSpeed, planes_);
    const orca::Body body{self, presentVelocity_[k], present_[k]};
    constexpr float reach = 2.0f * kAgentRadius;

    Vec2 chosen;
    if (method_ == AvoidMethod::Orca) {
        const std::size_t wallPlanes = planes_.size();
        for (const orca::Body& other : bodies_) {
            planes_.push_back(orca::agentPlane(body, other, reach, kAgentHorizon, kDt));
        }
        const orca::Solution s = orca::solve(planes_, wallPlanes, desired, steer::kMaxSpeed, scratch_);
        infeasible_ += !s.feasible;
        chosen = s.velocity;
    } else {
        chosen = rvo::choose(body, bodies_, planes_, desired, reach, steer::kMaxSpeed, seed_, tick_);
    }
    // Same acceleration limit as the steering: at most kMaxForce.
    return body.velocity + steer::truncate(chosen - body.velocity, steer::kMaxForce * kDt);
}

void AvoidSimulation::step() {
    presentPosition_.resize(present_.size());
    presentVelocity_.resize(present_.size());
    for (std::size_t k = 0; k < present_.size(); ++k) {
        presentPosition_[k] = position_[present_[k]];
        presentVelocity_[k] = velocity_[present_[k]];
    }
    scene_.updateGate(gate_, tick_, present_, presentPosition_);
    neighbors_.build(presentPosition_, side_, method_ == AvoidMethod::Separation ? steer::kNeighborRadius : kBodyNeighborRadius);

    ++tick_;
    std::size_t kept = 0;
    for (std::size_t k = 0; k < presentPosition_.size(); ++k) {
        const std::uint32_t id = present_[k];
        const Vec2 self = presentPosition_[k];
        const Vec2 desired = scene_.desiredVelocity(scene_.agents[id], self, gate_);
        const NavGrid& walls = scene_.walls(scene_.agents[id], self, gate_);
        Vec2 velocity = method_ == AvoidMethod::Separation ? separationVelocity(k, desired) : bodyVelocity(k, desired, walls);
        position_[id] = moveWithWalls(walls, self, self + velocity * kDt, velocity);
        velocity_[id] = velocity;
        if (scene_.finished(scene_.agents[id], position_[id])) finishTick_[id] = tick_;
    }
    // Leavers are removed after the update, which reads present_.
    for (const std::uint32_t id : present_) {
        if (finishTick_[id] == kNotFinished) present_[kept++] = id;
        else velocity_[id] = {0.0f, 0.0f};
    }
    present_.resize(kept);
}

void AvoidSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(position_.size());
    for (std::uint32_t id = 0; id < position_.size(); ++id) out[id] = {id, position_[id], velocity_[id]};
}

} // namespace throng
