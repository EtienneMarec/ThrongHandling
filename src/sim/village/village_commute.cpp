#include "sim/village/village_commute.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <algorithm>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kOffsetX = 20, kOffsetY = 21, kDeparture = 22;

} // namespace

CommuteSimulation::CommuteSimulation(const ScenarioConfig& scenario, const RunOptions& options, bool bothWays,
                                     std::uint32_t window)
    : bothWays_(bothWays), village_(generate(scenario.worldSide(), scenario.agentCount, scenario.seed)),
      walkers_(village_, options) {
    const std::uint64_t seed = scenario.seed;
    for (std::uint32_t id = 0; id < agentCount(); ++id) {
        const std::uint32_t object = leavesBed(id) ? village_.inhabitants[id].bed : village_.inhabitants[id].workplace;
        const Vec2 offset{rng::uniform(-0.4f, 0.4f, seed, id, 0, steer::kVillageBase + kOffsetX),
                          rng::uniform(-0.4f, 0.4f, seed, id, 0, steer::kVillageBase + kOffsetY)};
        walkers_.rest(id, village_.grid.center(village_.objects[object].cell) + offset * village_.grid.cellSize);
        const float share = rng::uniform01(seed, id, 0, steer::kVillageBase + kDeparture);
        departures_.push_back({static_cast<std::uint32_t>(share * static_cast<float>(window)), id});
    }
    std::sort(departures_.begin(), departures_.end(),
              [](const Departure& a, const Departure& b) { return a.tick != b.tick ? a.tick < b.tick : a.id < b.id; });
}

void CommuteSimulation::step() {
    for (; next_ < departures_.size() && departures_[next_].tick <= tick(); ++next_)
        walkers_.walkTo(departures_[next_].id, destination(departures_[next_].id));
    walkers_.step();
    for (const std::uint32_t id : walkers_.arrived()) walkers_.rest(id);
}

void CommuteSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agentCount());
    for (std::uint32_t id = 0; id < agentCount(); ++id) out[id] = {id, walkers_.position(id), walkers_.velocity(id)};
}

} // namespace throng::village
