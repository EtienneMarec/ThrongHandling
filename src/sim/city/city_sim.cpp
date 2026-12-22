#include "sim/city/city_sim.h"

#include "sim/city/lod.h"
#include "sim/common/steering.h"
#include "sim/nav/city.h"

namespace throng {

CitySimulation::CitySimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method,
                               CityAvoidance avoidance)
    : method_(method), avoidance_(avoidance), lod_(options.lod), grid_(city::generate(scenario.worldSide(), scenario.seed)) {
    // The grid covers whole cells, so the world is the grid.
    side_ = static_cast<float>(grid_.width) * grid_.cellSize;
    routes_ = std::make_unique<RouteService>(grid_, method, scenario.destinations, scenario.seed, options.pathBudget,
                                             options.crowdRoutes);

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

    if (routes_->watchesCrowd(tick_)) {
        for (const Route& a : agents_) routes_->countAgent(a, a.position);
        routes_->endCount();
    }
    // Routes first, so a route found this tick is walked this tick.
    routes_->serve(agents_, tick_);

    const bool bodies = avoidance_ != CityAvoidance::Separation;
    struct ById {
        const CitySimulation& sim;
        Vec2 position(std::uint32_t j) const { return sim.positions_[j]; }
        Vec2 velocity(std::uint32_t j) const { return sim.velocity_[j]; }
        std::uint32_t id(std::uint32_t j) const { return j; }
    };
    neighbors_.build(positions_, side_, bodies ? orca::kNeighborRadius : kNeighborRadius);
    std::uint64_t tested = 0;
    const Vec2 camera{side_ * 0.5f, side_ * 0.5f};
    for (std::uint32_t id = 0; id < n; ++id) {
        Route& a = agents_[id];
        const Vec2 self = a.position;
        const lod::Level level = lod::levelAt(lod_, camera, self);
        if (!level.decides(tick_, id)) {
            Vec2 velocity = velocity_[id];
            nextPosition_[id] = routes_->moveWithWalls(self, self + velocity * kDt, velocity);
            nextVelocity_[id] = velocity;
            continue;
        }
        const float dt = static_cast<float>(level.ticks) * kDt;
        bool lost = false;
        const Vec2 desired = a.waiting() ? Vec2{0.0f, 0.0f} : routes_->desiredVelocity(a, self, lost);
        if (lost) routes_->replan(id, a, tick_);
        const orca::Body body{self, velocity_[id], id};
        if (bodies && !level.abstract) {
            orca::findBodies(body, ById{*this}, [&](auto&& f) {
                neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
                    for (const std::uint32_t j : cell) f(j);
                });
            }, body_);
        }
        Vec2 velocity;
        if (level.abstract) {
            velocity = desired * lod::kAbstractSpeed;
        } else if (bodies && !(avoidance_ == CityAvoidance::Mixed && orca::crowded(body, body_))) {
            velocity = orca::turnTowards(body.velocity, orca::chooseVelocity(grid_, body, desired, body_, dt), dt);
        } else {
            terms_.clear();
            neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
                if (!bodies) tested += cell.size(); // findBodies counts the same candidates
                for (const std::uint32_t j : cell) {
                    Vec2 term;
                    if (separationTerm(self, positions_[j], term)) terms_.push_back({j, term});
                }
            });
            velocity = steerVelocity(velocity_[id], desired, keepRight(sumInIdOrder(terms_), desired));
        }
        const Vec2 position = routes_->moveWithWalls(self, self + velocity * kDt, velocity);
        nextPosition_[id] = position;
        nextVelocity_[id] = velocity;
    }
    neighborTests_ += tested + body_.tested;
    body_.tested = 0;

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
