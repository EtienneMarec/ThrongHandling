#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

// Scenario parameters shared by every simulation version.
// Density is constant: the square world grows with the agent count, so the number of neighbors
// per agent does not grow with N and curves at different N compare the same workload per agent.

namespace throng {

inline constexpr int kTicksPerSecond = 60;
inline constexpr float kDt = 1.0f / static_cast<float>(kTicksPerSecond);

// Step 6: the fixed scenes (sim/avoid/scene.h). None for every other scenario.
enum class SceneKind { None, Crossing, Door, DoorBothWays, DoorLanes, DoorTurns, Circle };

constexpr std::string_view sceneName(SceneKind kind) {
    switch (kind) {
    case SceneKind::Crossing: return "crossing";
    case SceneKind::Door: return "door";
    case SceneKind::DoorBothWays: return "door-both-ways";
    case SceneKind::DoorLanes: return "door-lanes";
    case SceneKind::DoorTurns: return "door-turns";
    case SceneKind::Circle: return "circle";
    case SceneKind::None: break;
    }
    return "none";
}

struct ScenarioConfig {
    std::uint64_t seed = 1;
    std::uint32_t agentCount = 1000;
    float density = 0.25f; // agents per square meter
    std::uint32_t destinations = 10; // step 5: shared destinations the agents walk between
    bool sameHours = false;          // track B1: everyone works from 8:00, instead of from 7:00 to 9:00 at random
    SceneKind scene = SceneKind::None; // step 6: replaces density, the scene has its own size

    float worldSide() const { return std::sqrt(static_cast<float>(agentCount) / density); }
};

} // namespace throng
