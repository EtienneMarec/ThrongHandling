#pragma once

#include "core/vec2.h"
#include "sim/simulation.h"

#include <cstdint>

// Step 7: level of detail of the AI. The farther an agent is from the camera, the less often it decides; every agent still
// moves at every tick, stopped by the walls. Between two decisions it keeps its velocity.
//
//   closer than Lod::near     decides every tick
//   closer than Lod::middle   every 4 ticks
//   closer than Lod::far      every 16 ticks
//   beyond                    abstract: every 16 ticks, along its route, without looking at the others
//
// Agents of one level take turns by id, so that every tick has the same share of them. An agent that decides every K ticks
// may change its velocity K times as much. Its level comes from its position alone: no state, nothing to keep in step.

namespace throng::lod {

inline constexpr std::uint32_t kMiddleTicks = 4, kFarTicks = 16; // powers of two

// Speed of an abstract agent, as a share of the one it wants: how fast agents get closer to where they go in the full
// simulation at the density of the project (docs/journal.md).
inline constexpr float kAbstractSpeed = 0.8f;

struct Level {
    std::uint32_t ticks = 1; // between two decisions
    bool abstract = false;

    bool decides(std::uint32_t tick, std::uint32_t id) const { return ((tick + id) & (ticks - 1)) == 0; }
};

inline Level levelAt(const Lod& lod, Vec2 camera, Vec2 p) {
    const float d2 = lengthSquared(p - camera);
    if (d2 < lod.near * lod.near) return {1, false};
    if (d2 < lod.middle * lod.middle) return {kMiddleTicks, false};
    return {kFarTicks, !(d2 < lod.far * lod.far)};
}

} // namespace throng::lod
