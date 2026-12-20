#include "sim/grid/grid_sim.h"

namespace throng {

namespace {

class Walker : public GridAgent {
public:
    using GridAgent::GridAgent;

    std::uint32_t update(const std::vector<std::unique_ptr<GridAgent>>& everyone, const UniformGrid& grid,
                         std::vector<NeighborTerm>& scratch, float side, std::uint64_t seed,
                         std::uint32_t tick) override {
        const Vec2 self = state_.position;
        std::uint32_t tested = 0;
        scratch.clear();
        grid.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
            tested += static_cast<std::uint32_t>(cell.size());
            for (const std::uint32_t j : cell) {
                Vec2 term;
                if (steer::separationTerm(self, everyone[j]->state().position, term)) scratch.push_back({j, term});
            }
        });

        // Cells come in row order, so ids are not sorted across cells. A handful of terms: insertion sort.
        for (std::size_t i = 1; i < scratch.size(); ++i) {
            const NeighborTerm key = scratch[i];
            std::size_t k = i;
            for (; k > 0 && scratch[k - 1].id > key.id; --k) scratch[k] = scratch[k - 1];
            scratch[k] = key;
        }
        Vec2 separation{0.0f, 0.0f};
        for (const NeighborTerm& n : scratch) separation = separation + n.term; // ascending id, as in naive

        next_ = steer::integrate(state_, separation, side, seed, id_, tick);
        return tested;
    }
};

} // namespace

GridSimulation::GridSimulation(const ScenarioConfig& scenario) : side_(scenario.worldSide()), seed_(scenario.seed) {
    agents_.reserve(scenario.agentCount);
    for (std::uint32_t id = 0; id < scenario.agentCount; ++id) {
        agents_.push_back(std::make_unique<Walker>(id, steer::spawn(side_, seed_, id)));
    }
    positions_.resize(agents_.size());
}

void GridSimulation::step() {
    for (std::size_t i = 0; i < agents_.size(); ++i) positions_[i] = agents_[i]->state().position;
    grid_.build(positions_, side_, steer::kNeighborRadius);
    for (auto& a : agents_) neighborTests_ += a->update(agents_, grid_, scratch_, side_, seed_, tick_);
    for (auto& a : agents_) a->commit();
    ++tick_;
}

void GridSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agents_.size());
    for (const auto& a : agents_) out[a->id()] = {a->id(), a->state().position, a->state().velocity};
}

} // namespace throng
