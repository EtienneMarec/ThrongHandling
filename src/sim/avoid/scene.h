#pragma once

#include "core/scenario.h"
#include "sim/avoid/orca_agent.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <span>
#include <vector>

// The fixed scenes of step 6. Unlike the other scenarios, their size does not depend on the agent count: what is
// compared is how each avoidance method handles the same crowd in the same place.
//
//   Crossing       two groups walk towards each other in a corridor 10 m wide
//   Door           one group leaves a 20 x 20 m room through a door 2 m wide
//   DoorBothWays   two groups, one in each room, swap rooms through that door
//   DoorLanes      DoorBothWays, but each group keeps right: it queues on the right of the door's axis
//                  and aims at the right half of the door
//   DoorTurns      DoorBothWays, but the door lets one group through at a time (DoorGate)
//   Circle         agents on a circle of radius 20 m, each walking to the opposite point
//
// Agents start at rest, at least 2 * kAgentRadius apart, at places drawn from the seed. An agent that reaches its
// finish leaves the scene.

namespace throng {

inline constexpr float kAgentRadius = orca::kBodyRadius; // m; an agent is a disk

struct SceneAgent {
    Vec2 start;
    Vec2 finish;             // Circle: the point to reach. Others: only x counts, the line to cross
    float direction = 1.0f;  // others than Circle: +1 walks towards +x, -1 towards -x
    float pathLength = 0.0f; // m, shortest way from start to finish, ignoring the other agents
};

// DoorTurns: which group may go through. The door is open to one group for kOpenTicks at most, less if nobody of that
// group is left before it, and only closes if the other group waits. Then those already in the door finish, and once they are
// 1 m out of it, it opens to the other group. Counted in ticks: no clock, no randomness.
struct DoorGate {
    float direction = 1.0f; // the group it is open to, or was before closing
    bool closing = false;
    std::uint32_t openedAt = 0;

    bool openTo(float d) const { return !closing && d == direction; }
};

struct Scene {
    SceneKind kind = SceneKind::None;
    NavGrid grid;
    NavGrid closedGrid; // DoorTurns: the same with the door walled up
    std::vector<SceneAgent> agents; // by id

    bool hasDoor() const { return kind == SceneKind::Door || bothWays(); }
    bool bothWays() const {
        return kind == SceneKind::DoorBothWays || kind == SceneKind::DoorLanes ||
               kind == SceneKind::DoorTurns;
    }
    // Height at which an agent at height y, walking in `direction`, wants to pass the door: the nearest one that
    // leaves room for its body, in the part of the door it may use.
    float doorTarget(float direction, float y) const;
    // DoorTurns: whether agent `a` at p may go through now. Once in the door or past it, always.
    bool mayPass(const SceneAgent& a, Vec2 p, const DoorGate& gate) const;
    // The walls for agent `a` at p. DoorTurns: the door is a wall for those it is closed to, and for those who are out
    // of it, so that nobody is pushed back in once the other group has its turn.
    const NavGrid& walls(const SceneAgent& a, Vec2 p, const DoorGate& gate) const;
    // Velocity agent `a` wants at p: full speed along its shortest way, or to its place in the queue if the door is not
    // open to it.
    Vec2 desiredVelocity(const SceneAgent& a, Vec2 p, const DoorGate& gate) const;
    // The gate for tick `tick`, from the positions of the agents `present` (ids) at its start.
    void updateGate(DoorGate& gate, std::uint32_t tick, std::span<const std::uint32_t> present,
                    std::span<const Vec2> positions) const;
    bool finished(const SceneAgent& a, Vec2 p) const;
};

inline constexpr float kDoorWallX = 21.0f; // the wall with the door covers [21, 22) m; the door [10, 12) m in y
inline constexpr float kDoorLow = 10.0f, kDoorHigh = 12.0f;

// Most agents a scene can start with.
std::uint32_t sceneCapacity(SceneKind kind);

Scene makeScene(SceneKind kind, std::uint32_t agents, std::uint64_t seed);

} // namespace throng
