#pragma once

#include "core/fingerprint.h"
#include "sim/common/uniform_grid.h"
#include "sim/avoid/scene.h"

#include <cstdint>
#include <span>
#include <vector>

// What step 6 measures on a scene, computed from the positions after each tick, outside the timed region.

namespace throng {

struct SceneReport {
    double finishedShare = 0.0;      // agents that reached their finish
    double timeRatioP50 = 0.0;       // of those: travel time / time of the shortest way at full speed
    double timeRatioP95 = 0.0;
    double overlapsPerAgentTick = 0.0; // neighbors closer than 2 * kAgentRadius, per agent present and per tick
    double depthP99 = 0.0;           // m, over every overlapping pair of every tick
    double depthMax = 0.0;
    double doorFlow = 0.0;           // agents per second through the door, 10th to 90th percentile of the passages
    std::uint32_t doorPassages = 0;  // agents that went through
    std::uint32_t stuckEvents = 0;   // periods of 5 s in which a present agent moved less than 1 m
    double stuckShare = 0.0;         // agents with at least one such period
    double meanAcceleration = 0.0;   // m/s2, per agent present and per tick: a restless agent keeps changing its mind
};

class SceneMetrics {
public:
    explicit SceneMetrics(const Scene& scene);

    // After tick `tick` (1 for the first). finishTicks[id] is the tick the agent left at, or above `tick`. An agent
    // that leaves at this tick no longer counts for overlaps.
    void add(std::uint32_t tick, std::span<const Vec2> positions, std::span<const Vec2> velocities,
             std::span<const std::uint32_t> finishTicks);
    SceneReport report() const;

private:
    static constexpr std::uint32_t kDepthBins = 5000; // of 0.1 mm

    const Scene& scene_;
    std::uint64_t agentTicks_ = 0;
    std::uint64_t pairs_ = 0;
    double speedChange_ = 0.0; // m/s, summed over agent-ticks
    std::vector<Vec2> lastVelocity_;
    std::vector<std::uint64_t> depthBins_;
    float depthMax_ = 0.0f;
    std::vector<Vec2> checkpoint_;
    std::vector<std::uint32_t> stuckPeriods_; // by id
    std::vector<std::uint32_t> finishTick_;   // by id, 0 = still there
    std::vector<std::uint32_t> doorTick_;     // by id, 0 = not through yet
    std::vector<Vec2> present_;
};

// Where the agents of a city are, averaged over the ticks it is given.
class TileMap {
public:
    static constexpr float kTile = 10.0f; // m

    void add(const std::vector<AgentSnapshot>& agents, float side);
    std::uint32_t width() const { return width_; }
    double mean(std::uint32_t x, std::uint32_t y) const;

private:
    std::uint32_t width_ = 0;
    std::uint32_t samples_ = 0;
    std::vector<std::uint64_t> count_;
};

// Overlapping pairs of a crowd of any size, on the ticks it is given.
class OverlapCounter {
public:
    void add(const std::vector<AgentSnapshot>& agents, float side);
    double perAgentTick() const; // neighbors closer than 2 * kAgentRadius
    double depthP99();           // m, over every overlapping pair seen

private:
    std::uint64_t agentTicks_ = 0;
    std::vector<float> depths_;
    std::vector<Vec2> positions_;
    UniformGrid grid_;
};

} // namespace throng
