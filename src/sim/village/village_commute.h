#pragma once

#include "sim/simulation.h"
#include "sim/village/walkers.h"

// Track B1b: trips without decisions, to see whether the village can be walked at all at rush hour. Everyone starts in bed
// and leaves for their workplace once, at a moment drawn evenly in `window` ticks. With `bothWays`, every other inhabitant
// goes the other way, from work to bed: people who come in and out meet at every door.

namespace throng::village {

inline constexpr std::uint32_t kTicksPerMinute = 120; // a minute of the village lasts 2 s, a day 48 minutes
inline constexpr std::uint32_t kRushTicks = 120 * kTicksPerMinute; // working hours are spread by +- 1 h

class CommuteSimulation final : public Simulation {
public:
    CommuteSimulation(const ScenarioConfig& scenario, const RunOptions& options, bool bothWays,
                      std::uint32_t window = kRushTicks);

    std::string_view name() const override { return bothWays_ ? "village-commute-both" : "village-commute"; }
    void step() override;
    std::uint32_t tick() const override { return walkers_.tick(); }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(village_.inhabitants.size()); }
    float worldSide() const override { return static_cast<float>(village_.grid.width) * village_.grid.cellSize; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return walkers_.neighborTests(); }
    const NavGrid* navGrid() const override { return &village_.grid; }
    const NavStats* navStats() const override { return &walkers_.stats(); }
    JobSystem* jobSystem() override { return walkers_.jobs(); }

    const Village& village() const { return village_; }
    const Walkers& walkers() const { return walkers_; }
    std::uint32_t destination(std::uint32_t id) const { return leavesBed(id) ? village_.inhabitants[id].workplace : village_.inhabitants[id].bed; }

private:
    bool leavesBed(std::uint32_t id) const { return !bothWays_ || id % 2 == 0; }

    bool bothWays_;
    Village village_;
    Walkers walkers_;
    struct Departure {
        std::uint32_t tick, id;
    };
    std::vector<Departure> departures_; // in order
    std::size_t next_ = 0;
};

} // namespace throng::village
