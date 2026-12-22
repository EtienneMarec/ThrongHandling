#include "sim/nav/follow_path.h"

#include "sim/common/steering.h"

#include <algorithm>
#include <cmath>

namespace throng::nav {

namespace {

constexpr float kWaypointRadius = 0.75f; // m; a waypoint counts as passed inside this distance
constexpr float kLookAhead = 5.0f;          // m; farthest waypoint an agent aims at
constexpr std::uint32_t kResyncBack = 2;  // path cells looked at behind the waypoint when pushed off the path
constexpr std::uint32_t kResyncAhead = 6; // and ahead of it

} // namespace

bool clearLine(const NavGrid& grid, Vec2 from, Vec2 to) {
    // Cells crossed by the segment, in order (Amanatides and Woo). Passing exactly through a corner counts as
    // crossing both cells beside it.
    const float size = grid.cellSize;
    auto x = static_cast<std::int64_t>(std::floor(from.x / size)), y = static_cast<std::int64_t>(std::floor(from.y / size));
    const auto endX = static_cast<std::int64_t>(std::floor(to.x / size)), endY = static_cast<std::int64_t>(std::floor(to.y / size));
    if (!grid.walkable(x, y)) return false;
    const Vec2 d = to - from;
    const std::int64_t stepX = d.x > 0.0f ? 1 : -1, stepY = d.y > 0.0f ? 1 : -1;
    const float inf = 1e30f;
    const float deltaX = d.x != 0.0f ? size / std::fabs(d.x) : inf, deltaY = d.y != 0.0f ? size / std::fabs(d.y) : inf;
    float nextX = d.x != 0.0f ? ((static_cast<float>(x + (stepX > 0 ? 1 : 0)) * size) - from.x) / d.x : inf;
    float nextY = d.y != 0.0f ? ((static_cast<float>(y + (stepY > 0 ? 1 : 0)) * size) - from.y) / d.y : inf;
    for (std::uint32_t guard = 0; (x != endX || y != endY) && guard < 64; ++guard) {
        if (nextX < nextY) {
            x += stepX;
            nextX += deltaX;
        } else if (nextY < nextX) {
            y += stepY;
            nextY += deltaY;
        } else {
            if (!grid.walkable(x + stepX, y) || !grid.walkable(x, y + stepY)) return false;
            x += stepX;
            y += stepY;
            nextX += deltaX;
            nextY += deltaY;
        }
        if (!grid.walkable(x, y)) return false;
    }
    return x == endX && y == endY;
}

PathTarget followPath(const NavGrid& grid, std::span<const std::uint32_t> path, std::uint32_t& waypoint, Vec2 position,
                      Vec2 goal) {
    // Next waypoint when the agent is near the current one, or already past it: closer to the following waypoint than
    // the current one is. The second test keeps an agent that misses a waypoint from circling it.
    while (waypoint + 1 < path.size()) {
        const Vec2 here = grid.center(path[waypoint]), after = grid.center(path[waypoint + 1]);
        if (!(lengthSquared(here - position) < kWaypointRadius * kWaypointRadius ||
              lengthSquared(after - position) < lengthSquared(after - here))) {
            break;
        }
        ++waypoint;
    }
    // Pushed off the path (a wall between the agent and its waypoint): back to the farthest path cell in a window
    // around the waypoint that it sees, else a new path from here.
    if (!clearLine(grid, position, grid.center(path[waypoint]))) {
        const std::uint32_t lo = waypoint > kResyncBack ? waypoint - kResyncBack : 0;
        const std::uint32_t hi = std::min<std::uint32_t>(waypoint + kResyncAhead, static_cast<std::uint32_t>(path.size()) - 1);
        bool found = false;
        for (std::uint32_t k = hi + 1; k-- > lo && !found;) {
            if (clearLine(grid, position, grid.center(path[k]))) {
                waypoint = k;
                found = true;
            }
        }
        if (!found) return {goal, true, true};
    }
    // Smoothing: one waypoint further each tick while the next one is in sight and within kLookAhead.
    if (waypoint + 1 < path.size()) {
        const Vec2 next = grid.center(path[waypoint + 1]);
        if (lengthSquared(next - position) < kLookAhead * kLookAhead && clearLine(grid, position, next)) ++waypoint;
    }
    if (waypoint + 1 >= path.size()) return {goal, true, false};
    return {grid.center(path[waypoint]), false, false};
}

Vec2 walkTowards(Vec2 position, Vec2 target, bool goal) {
    using namespace steer;
    const Vec2 to = target - position;
    const float dist2 = lengthSquared(to);
    if (!(dist2 > 0.0f)) return {0.0f, 0.0f};
    const float dist = std::sqrt(dist2);
    const float speed = goal && dist < kSlowRadius ? kMaxSpeed * (dist / kSlowRadius) : kMaxSpeed;
    return to * (speed / dist);
}

} // namespace throng::nav
