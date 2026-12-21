#pragma once

#include "sim/nav/nav_grid.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Optimal reciprocal collision avoidance, written for this project from the paper: J. van den Berg, S. J. Guy, M. Lin,
// D. Manocha, "Reciprocal n-Body Collision Avoidance", ISRR 2009 (Springer STAR 70, 2011, pp. 3-19).
//
// Each neighbor and each wall nearby allows a half-plane of velocities. The agent takes the allowed velocity closest to
// the one it wants (a 2D linear program); if there is none, the one whose worst violation is the smallest.
// No randomness: the constraints are solved in the order given.

namespace throng::orca {

// The velocities v with dot(normal, v) >= offset. `normal` is a unit vector.
struct HalfPlane {
    Vec2 normal;
    float offset = 0.0f;
};

struct Body {
    Vec2 position;
    Vec2 velocity;
    std::uint32_t id = 0;
};

// Velocities of `self` that avoid `other` for `horizon` seconds, if `other` makes the other half of the effort. Two
// bodies that overlap already must part within `overlapTime`. `reach` is the sum of the two radii.
HalfPlane agentPlane(const Body& self, const Body& other, float reach, float horizon, float overlapTime);

// Appends one half-plane per wall face or corner that a body of this radius at p, moving at up to maxSpeed, could
// touch within `horizon` seconds.
void addWallPlanes(const NavGrid& grid, Vec2 p, float radius, float horizon, float maxSpeed,
                   std::vector<HalfPlane>& planes);

struct Solution {
    Vec2 velocity;
    bool feasible = true; // false: no velocity satisfies every constraint
};

// Velocity of length <= maxSpeed closest to `wanted` that satisfies every plane. If there is none, the velocity with
// the smallest worst violation of planes [hard, end), keeping to planes [0, hard) if these leave any choice.
// `scratch` is memory reused between calls.
Solution solve(std::span<const HalfPlane> planes, std::size_t hard, Vec2 wanted, float maxSpeed,
               std::vector<HalfPlane>& scratch);

} // namespace throng::orca
