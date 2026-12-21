#include "sim/avoid/rvo.h"

#include "core/rng.h"
#include "core/scenario.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace throng::rvo {

namespace {

constexpr float kWallTolerance = 1e-5f;  // m/s
constexpr float kPartTime = 0.25f;       // s; two bodies that overlap should part within this time
constexpr std::uint32_t kStreamsPerSample = 64; // 32 attempts to fall inside the disk: 1 in 10^21 needs more

} // namespace

float timeToTouch(Vec2 offset, Vec2 relative, float reach) {
    // Smallest t > 0 with |offset - t relative| = reach.
    const float a = lengthSquared(relative);
    const float b = dot(offset, relative);
    const float c = lengthSquared(offset) - reach * reach;
    const float discriminant = b * b - a * c;
    if (!(b > 0.0f) || !(discriminant > 0.0f)) return std::numeric_limits<float>::infinity();
    // The small root as c / (b + sqrt): no difference of close numbers.
    return std::max(0.0f, c / (b + std::sqrt(discriminant)));
}

float penalty(const orca::Body& self, std::span<const orca::Body> neighbors, Vec2 wanted, float reach, float maxSpeed,
              Vec2 v, float enough) {
    const float detour = std::sqrt(lengthSquared(wanted - v));
    if (detour >= enough) return detour;
    float urgency = 0.0f; // 1 / seconds before the first collision
    for (const orca::Body& other : neighbors) {
        const Vec2 offset = other.position - self.position;
        const Vec2 relative = v * 2.0f - self.velocity - other.velocity;
        const float distance2 = lengthSquared(offset);
        if (distance2 > reach * reach) {
            urgency = std::max(urgency, 1.0f / std::max(timeToTouch(offset, relative, reach), kDt));
        } else {
            // Already overlapping, which the paper leaves open: no cost if they part fast enough, up to the cost of an
            // immediate collision or more if they do not. At the same place, ids choose the sides.
            const float distance = std::sqrt(distance2);
            const Vec2 toOther = distance > 0.0f ? offset * (1.0f / distance)
                                                 : Vec2{self.id < other.id ? -1.0f : 1.0f, 0.0f};
            const float missing = (reach - distance) / kPartTime + dot(toOther, relative);
            urgency = std::max(urgency, missing / (maxSpeed * kDt));
        }
        if (detour + kWeight * urgency >= enough) break;
    }
    return detour + kWeight * urgency;
}

Vec2 choose(const orca::Body& self, std::span<const orca::Body> neighbors, std::span<const orca::HalfPlane> walls,
            Vec2 wanted, float reach, float maxSpeed, std::uint64_t seed, std::uint32_t tick) {
    Vec2 best{0.0f, 0.0f};
    float bestWall = std::numeric_limits<float>::infinity(), bestPenalty = bestWall;
    const auto consider = [&](Vec2 v) {
        float wall = 0.0f; // worst violation of a wall plane
        for (const orca::HalfPlane& p : walls) wall = std::max(wall, p.offset - dot(p.normal, v));
        if (wall <= kWallTolerance) wall = 0.0f;
        if (wall > bestWall) return;
        const float cost = penalty(self, neighbors, wanted, reach, maxSpeed, v, wall < bestWall ? 1e30f : bestPenalty);
        if (wall < bestWall || cost < bestPenalty) {
            best = v;
            bestWall = wall;
            bestPenalty = cost;
        }
    };
    consider(wanted);
    consider(self.velocity);
    consider({0.0f, 0.0f});
    for (std::uint32_t s = 0; s < kSamples; ++s) {
        consider(steer::randomInDisk(maxSpeed, seed, self.id, tick, steer::kRvoBase + s * kStreamsPerSample));
    }
    return best;
}

} // namespace throng::rvo
