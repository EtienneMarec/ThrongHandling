#pragma once

#include <cmath>
#include <cstdint>

// Scenario parameters shared by every simulation version.
// Density is constant: the square world grows with the agent count, so the number of neighbors
// per agent does not grow with N and curves at different N compare the same workload per agent.

namespace throng {

inline constexpr int kTicksPerSecond = 60;
inline constexpr float kDt = 1.0f / static_cast<float>(kTicksPerSecond);

struct ScenarioConfig {
    std::uint64_t seed = 1;
    std::uint32_t agentCount = 1000;
    float density = 0.25f; // agents per square meter
    std::uint32_t destinations = 10; // step 5: shared destinations the agents walk between

    float worldSide() const { return std::sqrt(static_cast<float>(agentCount) / density); }
};

} // namespace throng
