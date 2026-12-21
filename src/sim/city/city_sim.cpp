#include "sim/city/city_sim.h"

#include "sim/common/steering.h"
#include "sim/nav/city.h"

namespace throng {

CitySimulation::CitySimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method)
    : method_(method), grid_(city::generate(scenario.worldSide(), scenario.seed)) {
    // The grid covers whole cells, so the world is the grid.
    side_ = static_cast<float>(grid_.width) * grid_.cellSize;
    routes_ = std::make_unique<RouteService>(grid_, method, scenario.destinations, scenario.seed, options.pathBudget);

    agents_.resize(scenario.agentCount);
    velocity_.resize(scenario.agentCount);
    positions_.resize(scenario.agentCount);
    nextPosition_.resize(scenario.agentCount);
    nextVelocity_.resize(scenario.agentCount);
    for (std::uint32_t id = 0; id < scenario.agentCount; ++id) {
        routes_->spawn(id, agents_[id], 0);
        positions_[id] = agents_[id].position;
    }
}

void CitySimulation::step() {
    using namespace steer;
    const auto n = static_cast<std::uint32_t>(agents_.size());

    // Routes first, so a route found this tick is walked this tick.
    routes_->serve(agents_, tick_);

    neighbors_.build(positions_, side_, kNeighborRadius);
    std::uint64_t tested = 0;
    for (std::uint32_t id = 0; id < n; ++id) {
        Route& a = agents_[id];
        const Vec2 self = a.position;
        terms_.clear();
        neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
            tested += cell.size();
            for (const std::uint32_t j : cell) {
                Vec2 term;
                if (separationTerm(self, positions_[j], term)) terms_.push_back({j, term});
            }
        });
        const Vec2 separation = sumInIdOrder(terms_);

        bool lost = false;
        const Vec2 desired = a.waiting() ? Vec2{0.0f, 0.0f} : routes_->desiredVelocity(a, self, lost);
        if (lost) routes_->replan(id, a, tick_);
        Vec2 push = separation;
        // Keep right: the part of the separation that pushes straight back against the desired direction is turned
        // to the right of it, so two agents meeting head-on step aside instead of stopping face to face.
        const float desired2 = lengthSquared(desired);
        const float against = dot(push, desired);
        if (desired2 > 0.0f && against < 0.0f) {
            const Vec2 right{desired.y, -desired.x};
            push = push + right * (-against / desired2) * kKeepRight;
        }
        Vec2 force = (desired - velocity_[id]) * kWeightArrive + push * kWeightSeparation;
        force = truncate(force, kMaxForce);
        Vec2 velocity = truncate(velocity_[id] + force * kDt, kMaxSpeed);
        const Vec2 position = routes_->moveWithWalls(self, self + velocity * kDt, velocity);
        nextPosition_[id] = position;
        nextVelocity_[id] = velocity;
    }
    neighborTests_ += tested;

    ++tick_;
    for (std::uint32_t id = 0; id < n; ++id) {
        Route& a = agents_[id];
        a.position = nextPosition_[id];
        velocity_[id] = nextVelocity_[id];
        if (!a.waiting()) {
            if (lengthSquared(routes_->goal(a) - a.position) < kPlaceRadius * kPlaceRadius) {
                // Arrived: the agent enters the place; another one comes into the city somewhere else (same id).
                routes_->arrive(id, a, tick_);
                velocity_[id] = {0.0f, 0.0f};
            } else if (tick_ - a.checkTick >= kProgressTicks) {
                if (lengthSquared(a.position - a.checkpoint) < kMinProgress * kMinProgress) {
                    routes_->giveUp(id, a, tick_);
                } else {
                    a.checkpoint = a.position;
                    a.checkTick = tick_;
                }
            }
        }
        positions_[id] = a.position;
    }
}

void CitySimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agents_.size());
    for (std::uint32_t id = 0; id < agents_.size(); ++id) {
        out[id] = {id, agents_[id].position, velocity_[id]};
    }
}

} // namespace throng
