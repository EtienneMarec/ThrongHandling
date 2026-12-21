#pragma once

#include "sim/avoid/orca.h"

#include <cstdint>
#include <span>

// Reciprocal velocity obstacles by sampling, written for this project from the paper: J. van den Berg, M. Lin,
// D. Manocha, "Reciprocal Velocity Obstacles for Real-Time Multi-Agent Navigation", ICRA 2008.
//
// The agent tries a fixed number of velocities and keeps the one with the smallest penalty: distance to the velocity
// it wants, plus kWeight over the time before the first collision. The reciprocal part: a velocity v is judged as if
// the agent did only half of the change, that is with the relative velocity 2 v - (own velocity) - (the other's).

namespace throng::rvo {

inline constexpr std::uint32_t kSamples = 64; // random velocities tried per agent and per tick
// How much a collision one second away costs, in m/s of detour (so meters). The paper leaves it open; chosen, like
// kSamples, on other seeds than those of the results (docs/journal.md).
inline constexpr float kWeight = 2.0f;

// Seconds before two disks `offset` apart (other - self) touch, self moving at `relative` seen from the other;
// infinity if they never do. They must not overlap already.
float timeToTouch(Vec2 offset, Vec2 relative, float reach);

// Penalty of moving at v. May stop early and return any value >= `enough` when the penalty is at least that.
float penalty(const orca::Body& self, std::span<const orca::Body> neighbors, Vec2 wanted, float reach, float maxSpeed,
              Vec2 v, float enough = 1e30f);

// Best velocity among: the wanted one, the current one, zero, and kSamples random ones of length <= maxSpeed drawn
// from (seed, self.id, tick). Velocities that break a wall plane lose to any that does not.
Vec2 choose(const orca::Body& self, std::span<const orca::Body> neighbors, std::span<const orca::HalfPlane> walls,
            Vec2 wanted, float reach, float maxSpeed, std::uint64_t seed, std::uint32_t tick);

} // namespace throng::rvo
