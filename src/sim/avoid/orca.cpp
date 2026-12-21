#include "sim/avoid/orca.h"

#include <algorithm>
#include <cmath>

namespace throng::orca {

namespace {

constexpr float kParallel = 1e-5f;  // two directions with a smaller sine count as parallel
constexpr float kTolerance = 1e-5f; // m/s; a smaller violation counts as none

float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
float violation(const HalfPlane& p, Vec2 v) { return p.offset - dot(p.normal, v); }

// What the program looks for: the point closest to `aim`, or the farthest one along the unit vector `aim`.
struct Objective {
    Vec2 aim;
    bool direction = false;
};

// Best point of the border of planes[i], within the disk and planes [0, i). False if there is none.
bool solveOnBorder(std::span<const HalfPlane> planes, std::size_t i, const Objective& objective, float maxSpeed,
                   Vec2& v) {
    const HalfPlane& line = planes[i];
    const Vec2 foot = line.normal * line.offset;          // point of the border closest to zero
    const Vec2 along{-line.normal.y, line.normal.x};
    const float room = maxSpeed * maxSpeed - line.offset * line.offset;
    if (room < 0.0f) return false;
    float high = std::sqrt(room), low = -high;
    for (std::size_t j = 0; j < i; ++j) {
        // dot(n_j, foot + t * along) >= offset_j
        const float slope = dot(planes[j].normal, along);
        const float need = violation(planes[j], foot);
        if (std::fabs(slope) <= kParallel) {
            if (need > kTolerance) return false;
            continue;
        }
        const float t = need / slope;
        if (slope > 0.0f) low = std::max(low, t);
        else high = std::min(high, t);
        if (low > high) return false;
    }
    const float wish = dot(objective.aim, along);
    const float t = objective.direction ? (wish > 0.0f ? high : low) : std::min(std::max(wish, low), high);
    v = foot + along * t;
    return true;
}

// Incremental 2D linear program: planes are added one by one; when the best point so far breaks the new one, the best
// point is on its border. Returns how many planes `v` satisfies: planes.size() on success, else the index of the
// plane that left no point (v is then the best point for the planes before it).
std::size_t solveInOrder(std::span<const HalfPlane> planes, const Objective& objective, float maxSpeed, Vec2& v) {
    if (objective.direction) {
        v = objective.aim * maxSpeed;
    } else {
        const float length2 = lengthSquared(objective.aim);
        v = length2 > maxSpeed * maxSpeed ? objective.aim * (maxSpeed / std::sqrt(length2)) : objective.aim;
    }
    for (std::size_t i = 0; i < planes.size(); ++i) {
        if (violation(planes[i], v) <= kTolerance) continue;
        if (!solveOnBorder(planes, i, objective, maxSpeed, v)) return i;
    }
    return planes.size();
}

} // namespace

HalfPlane agentPlane(const Body& self, const Body& other, float reach, float horizon, float overlapTime) {
    // The relative velocities that lead to a collision within T seconds are a cone with its tip cut off: the cone from
    // zero around the disk (offset, reach), closed by the disk (offset / T, reach / T). u is the smallest change that
    // takes the relative velocity to the border of that shape; each agent takes half of it.
    const Vec2 offset = other.position - self.position;
    const Vec2 relative = self.velocity - other.velocity;
    const float distance2 = lengthSquared(offset);
    const bool overlap = distance2 <= reach * reach;
    const float time = overlap ? overlapTime : horizon;
    const Vec2 fromTip = relative - offset * (1.0f / time);
    const float ahead = dot(fromTip, offset);
    const float fromTip2 = lengthSquared(fromTip);

    Vec2 normal;     // out of the shape, at the closest point of its border
    float change = 0.0f; // signed length of u along the normal
    if (overlap || (ahead < 0.0f && ahead * ahead > reach * reach * fromTip2)) {
        // Closest to the disk at the tip.
        const float length = std::sqrt(fromTip2);
        if (length > 0.0f) normal = fromTip * (1.0f / length);
        else normal = {self.id < other.id ? 1.0f : -1.0f, 0.0f}; // same place, same velocity: ids choose the sides
        change = reach / time - length;
    } else {
        // Closest to one side of the cone, a tangent from zero to the disk. Dead ahead, both agents take the same side
        // as seen by each, so they step apart.
        const float tangent = std::sqrt(distance2 - reach * reach);
        const float inverse = 1.0f / distance2;
        if (cross(offset, fromTip) > 0.0f) {
            const Vec2 side = Vec2{offset.x * tangent - offset.y * reach, offset.x * reach + offset.y * tangent} * inverse;
            normal = {-side.y, side.x};
        } else {
            const Vec2 side = Vec2{offset.x * tangent + offset.y * reach, offset.y * tangent - offset.x * reach} * inverse;
            normal = {side.y, -side.x};
        }
        change = -dot(relative, normal);
    }
    return {normal, dot(self.velocity, normal) + 0.5f * change};
}

void addWallPlanes(const NavGrid& grid, Vec2 p, float radius, float horizon, float maxSpeed,
                   std::vector<HalfPlane>& planes) {
    const float size = grid.cellSize;
    const float range = radius + maxSpeed * horizon;
    const auto cellOf = [&](float v) { return static_cast<std::int64_t>(std::floor(v / size)); };
    const std::int64_t px = cellOf(p.x), py = cellOf(p.y);
    for (std::int64_t y = cellOf(p.y - range); y <= cellOf(p.y + range); ++y) {
        for (std::int64_t x = cellOf(p.x - range); x <= cellOf(p.x + range); ++x) {
            if (grid.walkable(x, y)) continue; // outside the grid is wall
            // The two cells beside this one on the agent's side. If one of them is a wall, this cell's closest point is
            // hidden behind it or inside a flat wall: keeping it would slow agents that walk along the wall.
            const std::int64_t stepX = px < x ? -1 : (px > x ? 1 : 0), stepY = py < y ? -1 : (py > y ? 1 : 0);
            if (stepX != 0 && !grid.walkable(x + stepX, y)) continue;
            if (stepY != 0 && !grid.walkable(x, y + stepY)) continue;
            const float left = static_cast<float>(x) * size, low = static_cast<float>(y) * size;
            const Vec2 closest{std::min(std::max(p.x, left), left + size), std::min(std::max(p.y, low), low + size)};
            const Vec2 away = p - closest;
            const float distance2 = lengthSquared(away);
            if (distance2 >= range * range) continue;
            Vec2 normal{static_cast<float>(stepX), static_cast<float>(stepY)};
            float distance = 0.0f;
            if (distance2 > 0.0f) {
                distance = std::sqrt(distance2);
                normal = away * (1.0f / distance);
            } else if (stepX != 0 && stepY != 0) {
                normal = normal * std::sqrt(0.5f);
            }
            // The wall stands still, so the agent makes all the effort: close no more than the gap in `horizon`.
            planes.push_back({normal, (radius - distance) / horizon});
        }
    }
}

Solution solve(std::span<const HalfPlane> planes, std::size_t hard, Vec2 wanted, float maxSpeed,
               std::vector<HalfPlane>& scratch) {
    Solution s;
    const std::size_t satisfied = solveInOrder(planes, {wanted, false}, maxSpeed, s.velocity);
    if (satisfied == planes.size()) return s;
    s.feasible = false;
    std::size_t first = satisfied;
    if (satisfied < hard) { // the hard planes contradict each other: all of them become soft
        hard = 0;
        first = 0;
    }

    // Smallest worst violation. While the planes are added one by one, `worst` is the best worst violation of those
    // before i. If plane i is broken more than that, it is the most broken one at the new best point: look for the
    // point farthest inside it among those where no earlier plane is broken more.
    float worst = 0.0f;
    for (std::size_t i = first; i < planes.size(); ++i) {
        if (violation(planes[i], s.velocity) <= worst + kTolerance) continue;
        scratch.assign(planes.begin(), planes.begin() + static_cast<std::ptrdiff_t>(hard));
        for (std::size_t j = hard; j < i; ++j) {
            // violation_j <= violation_i  <=>  dot(n_j - n_i, v) >= offset_j - offset_i
            const Vec2 difference = planes[j].normal - planes[i].normal;
            const float length = std::sqrt(lengthSquared(difference));
            if (length <= kParallel) continue; // same direction: i is broken more than j wherever v is
            scratch.push_back({difference * (1.0f / length), (planes[j].offset - planes[i].offset) / length});
        }
        Vec2 v;
        if (solveInOrder(scratch, {planes[i].normal, true}, maxSpeed, v) == scratch.size()) s.velocity = v;
        // Else: rounding left no point where one must exist (the best point so far, at least). Keep it.
        worst = violation(planes[i], s.velocity);
    }
    return s;
}

} // namespace throng::orca
