#pragma once

#include "sim/common/job_system.h"
#include "sim/village/village_sim.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// Track C1: several villages and one player who goes from one to the next. Only the village around the player is simulated with
// bodies, with the levels of detail centered on the player; the others live away (Walkers::setAway): same needs, same decisions, same
// places, but a trip is an hour of arrival.
//
// The villages stand on a loop, kVillageGap meters apart. The player goes around it at a constant speed, over the middle of every
// village. A village changes at most once per tick, and between two ticks:
//   - it gets bodies when the player comes closer than kNearDistance to its edge;
//   - it loses them when the player is farther than kFarDistance. The gap between the two avoids going back and forth.
//
// Threads: the village with bodies uses all of them, phase after phase; the others are one task each.

namespace throng::village {

inline constexpr float kVillageGap = 500.0f, kNearDistance = 150.0f, kFarDistance = 250.0f; // m, from edge to edge or to the player

class World {
public:
    // everyone: bodies in every village all the time, for comparison. The levels of detail still follow the player.
    World(std::uint32_t villages, const ScenarioConfig& each, const RunOptions& options, MindKind mind, float playerSpeed, bool everyone = false);

    // The two parts of a tick, to be called in turn: villages that change, then everyone's tick.
    std::uint32_t switchVillages(); // how many have changed
    void step();

    std::uint32_t tick() const { return tick_; }
    std::uint32_t villageCount() const { return static_cast<std::uint32_t>(villages_.size()); }
    const VillageSimulation& village(std::uint32_t v) const { return *villages_[v]; }
    // The player, seen from the corner of a village.
    Vec2 playerFrom(std::uint32_t v) const;
    // From the player to the edge of a village, 0 inside.
    float distance(std::uint32_t v) const;
    std::uint64_t stateHash() const;

    // Track C2: the whole world between two ticks, in bytes, for the same program. `mapBytes`: part of them about the maps.
    std::vector<std::uint8_t> save(std::size_t* mapBytes = nullptr) const;
    // Goes on from there, for a world made with the same scenario and options, threads aside. Throws std::runtime_error, and changes
    // nothing, if the save is cut, damaged, from another version or from another world.
    void load(std::span<const std::uint8_t> save);

private:
    std::vector<std::uint8_t> signature() const;

    JobSystem jobs_;
    bool everyone_;
    float side_, step_; // of a village; meters of the player per tick
    std::uint32_t tick_ = 0;
    std::vector<std::unique_ptr<VillageSimulation>> villages_;
    std::vector<std::uint32_t> away_; // this tick
};

} // namespace throng::village
