#pragma once

#include "core/vec2.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <span>

// How an agent walks along a path of cells (A*, HPA*), shared by the city and the village.

namespace throng::nav {

// True if the segment crosses walkable cells only (a corner between two walls blocks it). Up to 64 cells.
bool clearLine(const NavGrid& grid, Vec2 from, Vec2 to);

struct PathTarget {
    Vec2 point;        // where to walk now
    bool last = true;  // it is the goal
    bool lost = false; // no cell of the path is in sight any more: a new path is needed
};

// What an agent at `position` aims at on a non-empty `path` that ends in the cell of `goal`; advances `waypoint`.
PathTarget followPath(const NavGrid& grid, std::span<const std::uint32_t> path, std::uint32_t& waypoint, Vec2 position,
                      Vec2 goal);

// Velocity towards `target`: full speed, slowing down inside steer::kSlowRadius if it is the goal.
Vec2 walkTowards(Vec2 position, Vec2 target, bool goal);

} // namespace throng::nav
