#include "sim/naive/naive_sim.h"

namespace throng {

namespace {

// The only agent kind for now. The virtual call is the point: it is the baseline's dispatch cost.
class Walker : public NaiveAgent {
public:
    using NaiveAgent::NaiveAgent;

    void update(const std::vector<std::unique_ptr<NaiveAgent>>& everyone, float side, std::uint64_t seed,
                std::uint32_t tick) override {
        Vec2 separation{0.0f, 0.0f};
        for (const auto& other : everyone) { // ascending id; self adds nothing (distance 0)
            separation = steer::addSeparation(separation, state_.position, other->state().position);
        }
        next_ = steer::integrate(state_, separation, side, seed, id_, tick);
    }
};

} // namespace

NaiveSimulation::NaiveSimulation(const ScenarioConfig& scenario)
    : side_(scenario.worldSide()), seed_(scenario.seed) {
    agents_.reserve(scenario.agentCount);
    for (std::uint32_t id = 0; id < scenario.agentCount; ++id) {
        agents_.push_back(std::make_unique<Walker>(id, steer::spawn(side_, seed_, id)));
    }
}

void NaiveSimulation::step() {
    for (auto& a : agents_) a->update(agents_, side_, seed_, tick_);
    for (auto& a : agents_) a->commit();
    neighborTests_ += static_cast<std::uint64_t>(agents_.size()) * agents_.size(); // every agent tests everyone
    ++tick_;
}

void NaiveSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agents_.size());
    for (const auto& a : agents_) out[a->id()] = {a->id(), a->state().position, a->state().velocity};
}

} // namespace throng
