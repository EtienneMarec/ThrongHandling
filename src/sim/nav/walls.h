#pragma once

#include "sim/nav/nav_grid.h"

// How walls stop a moving agent, the same for every version with a navigation grid (steps 5 and 6).

namespace throng {

inline bool isOpen(const NavGrid& grid, Vec2 p) {
    const float width = static_cast<float>(grid.width) * grid.cellSize;
    const float height = static_cast<float>(grid.height) * grid.cellSize;
    if (!(p.x >= 0.0f && p.y >= 0.0f && p.x < width && p.y < height)) return false;
    return grid.walkable(grid.cellAt(p));
}

// Next position from p moving to `to`: the agent slides along the wall it meets (one axis kept, the velocity component
// of the other zeroed) or stays. It never enters a wall cell nor crosses a wall corner diagonally.
inline Vec2 moveWithWalls(const NavGrid& grid, Vec2 p, Vec2 to, Vec2& velocity) {
    if (isOpen(grid, to)) {
        // A diagonal move between two wall cells that touch at a corner would cross the corner: blocked.
        const std::uint32_t from = grid.cellAt(p), dest = grid.cellAt(to);
        const bool diagonal = grid.cellX(from) != grid.cellX(dest) && grid.cellY(from) != grid.cellY(dest);
        if (!diagonal || isOpen(grid, {to.x, p.y}) || isOpen(grid, {p.x, to.y})) return to;
    }
    if (isOpen(grid, {to.x, p.y})) {
        velocity.y = 0.0f;
        return {to.x, p.y};
    }
    if (isOpen(grid, {p.x, to.y})) {
        velocity.x = 0.0f;
        return {p.x, to.y};
    }
    velocity = {0.0f, 0.0f};
    return p;
}

} // namespace throng
