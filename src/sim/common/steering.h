#pragma once

#include "core/rng.h"
#include "core/scenario.h"
#include "core/vec2.h"

#include <cmath>
#include <cstdint>

// Steering behaviors shared by every simulation version from step 1 on (Reynolds, "Steering Behaviors For
// Autonomous Characters", GDC 1999): arrive at a goal, wander, separate from neighbors.
//
// Every version must call these exact functions, in this exact order, for the state to stay bit-identical:
//   1. sum = {0, 0}; for each neighbor j in ascending id order: sum = addSeparation(sum, p_i, p_j)
//   2. next = integrate(state, sum, ...)
// The separation sum is the only part that depends on other agents; what an optimized version changes is
// how it finds the neighbors, never the arithmetic. No trigonometry, no FMA (see cmake/ThrongCompilerFlags).

namespace throng::steer {

// One agent's full state. Position and velocity are the canonical (fingerprinted) fields; goal and wander
// only act through the velocity, so a divergence in them shows up in the fingerprint one tick later.
struct AgentState {
    Vec2 position;
    Vec2 velocity;
    Vec2 goal;
    Vec2 wander; // unit vector, slowly drifting: the wander target of Reynolds, kept in world space
};

inline constexpr float kMaxSpeed = 1.5f;          // m/s
inline constexpr float kMaxForce = 3.0f;          // m/s^2
inline constexpr float kNeighborRadius = 2.0f;    // m; separation ignores agents farther than this
inline constexpr float kNeighborRadius2 = kNeighborRadius * kNeighborRadius;
inline constexpr float kSlowRadius = 3.0f;        // m; arrive slows down inside this distance
inline constexpr float kGoalReachedRadius = 1.0f; // m; a new goal is drawn inside this distance
inline constexpr float kGoalRange = 20.0f;        // m; new goals are drawn within this distance (keeps density even)
inline constexpr float kWanderJitter = 0.3f;      // per tick, before renormalizing the wander vector
inline constexpr float kWeightArrive = 1.0f;
inline constexpr float kWeightSeparation = 2.0f;
inline constexpr float kWeightWander = 0.5f;

// RNG streams. Stream ids are never reused for another purpose.
enum Stream : std::uint32_t {
    kSpawnX = 1,
    kSpawnY = 2,
    kWanderX = 10,
    kWanderY = 11,
    kGoalBase = 1000,  // kGoalBase + 2*attempt (+1 for y), drawn at the tick the goal is reached
    kSpawnDirBase = 3000, // kSpawnDirBase + 2*attempt (+1 for y), initial wander vector
    kCityBase = 5000,     // city generation (sim/nav/city.cpp): kCityBase + 0..99, drawn per block at tick 0
    kNavBase = 6000,      // step 5 agents (sim/city/route_service.cpp): kNavBase + 0..999
    kSceneBase = 7000,    // step 6 scenes (sim/avoid/scene.cpp): kSceneBase + 0..99, drawn at tick 0
    kVillageBase = 8000,  // track B1 (sim/village/village.cpp): kVillageBase + 0..99, drawn at generation
    kRvoBase = 100000,    // step 6 candidate velocities (sim/avoid/rvo.cpp): 64 streams per candidate
};

// Separation term of one neighbor: (p_i - p_j) / d^2, so the push grows as 1/d. Returns false, and leaves
// `term` alone, for agents at the exact same position (d = 0) and agents out of range: they add nothing.
// Versions that filter neighbors first (grid) compute the terms, sort them by id, then add them with `sum + term`.
inline bool separationTerm(Vec2 self, Vec2 other, Vec2& term) {
    const Vec2 d = self - other;
    const float d2 = lengthSquared(d);
    if (d2 > 0.0f && d2 < kNeighborRadius2) {
        const float inv = 1.0f / d2;
        term = d * inv;
        return true;
    }
    return false;
}

inline Vec2 addSeparation(Vec2 sum, Vec2 self, Vec2 other) {
    Vec2 term;
    return separationTerm(self, other, term) ? sum + term : sum;
}

inline Vec2 truncate(Vec2 v, float maxLength) {
    const float len2 = lengthSquared(v);
    if (len2 > maxLength * maxLength) return v * (maxLength / std::sqrt(len2));
    return v;
}

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Uniform point in a disk of radius `range`, by rejection sampling (no trigonometry). Every attempt reads its
// own pair of streams, so the result does not depend on anything but (seed, id, tick).
inline Vec2 randomInDisk(float range, std::uint64_t seed, std::uint32_t id, std::uint32_t tick, std::uint32_t base) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const float x = rng::uniform(-1.0f, 1.0f, seed, id, tick, base + 2 * attempt);
        const float y = rng::uniform(-1.0f, 1.0f, seed, id, tick, base + 2 * attempt + 1);
        if (x * x + y * y <= 1.0f) return Vec2{x, y} * range;
    }
}

// Mirrors a coordinate that left [0, side] back inside (then clamps, for worlds smaller than the goal range).
// Clamping alone would put every out-of-world goal exactly on the border and line agents up along the walls.
inline float reflectInside(float v, float side) {
    if (v < 0.0f) v = -v;
    else if (v > side) v = side - (v - side);
    return clampf(v, 0.0f, side);
}

inline Vec2 newGoal(Vec2 position, float side, std::uint64_t seed, std::uint32_t id, std::uint32_t tick) {
    const Vec2 g = position + randomInDisk(kGoalRange, seed, id, tick, kGoalBase);
    return {reflectInside(g.x, side), reflectInside(g.y, side)};
}

inline AgentState spawn(float side, std::uint64_t seed, std::uint32_t id) {
    AgentState s;
    s.position = {rng::uniform(0.0f, side, seed, id, 0, kSpawnX), rng::uniform(0.0f, side, seed, id, 0, kSpawnY)};
    s.velocity = {0.0f, 0.0f};
    for (std::uint32_t attempt = 0;; ++attempt) {
        const float x = rng::uniform(-1.0f, 1.0f, seed, id, 0, kSpawnDirBase + 2 * attempt);
        const float y = rng::uniform(-1.0f, 1.0f, seed, id, 0, kSpawnDirBase + 2 * attempt + 1);
        const float len2 = x * x + y * y;
        if (len2 > 0.01f && len2 <= 1.0f) {
            s.wander = Vec2{x, y} * (1.0f / std::sqrt(len2));
            break;
        }
    }
    s.goal = newGoal(s.position, side, seed, id, 0);
    return s;
}

inline constexpr float kKeepRight = 1.0f; // share of the head-on separation turned to the right

// Keep right (steps 5 and 6): the part of the separation that pushes straight back against the desired direction is
// turned to the right of it, so two agents meeting head-on step aside instead of stopping face to face.
inline Vec2 keepRight(Vec2 push, Vec2 desired) {
    const float desired2 = lengthSquared(desired);
    const float against = dot(push, desired);
    if (desired2 > 0.0f && against < 0.0f) {
        const Vec2 right{desired.y, -desired.x};
        push = push + right * (-against / desired2) * kKeepRight;
    }
    return push;
}

// Next velocity without wander (steps 5 and 6).
inline Vec2 steerVelocity(Vec2 velocity, Vec2 desired, Vec2 push) {
    const Vec2 force = truncate((desired - velocity) * kWeightArrive + push * kWeightSeparation, kMaxForce);
    return truncate(velocity + force * kDt, kMaxSpeed);
}

// Next state of one agent, from its own state and the separation sum over its neighbors at the current tick.
inline AgentState integrate(const AgentState& s, Vec2 separation, float side, std::uint64_t seed, std::uint32_t id,
                            std::uint32_t tick) {
    // Arrive: full speed toward the goal, slowing down linearly inside kSlowRadius.
    const Vec2 toGoal = s.goal - s.position;
    const float dist2 = lengthSquared(toGoal);
    Vec2 desired{0.0f, 0.0f};
    if (dist2 > 0.0f) {
        const float dist = std::sqrt(dist2);
        const float speed = dist < kSlowRadius ? kMaxSpeed * (dist / kSlowRadius) : kMaxSpeed;
        desired = toGoal * (speed / dist);
    }
    const Vec2 arrive = desired - s.velocity;

    // Wander: jitter the unit wander vector, then put it back on the unit circle.
    Vec2 wander = s.wander + Vec2{rng::uniform(-1.0f, 1.0f, seed, id, tick, kWanderX),
                                  rng::uniform(-1.0f, 1.0f, seed, id, tick, kWanderY)} * kWanderJitter;
    const float w2 = lengthSquared(wander);
    wander = w2 > 0.0f ? wander * (1.0f / std::sqrt(w2)) : s.wander;

    Vec2 force = arrive * kWeightArrive + separation * kWeightSeparation;
    force = force + wander * kWeightWander;
    force = truncate(force, kMaxForce);

    AgentState n;
    n.velocity = truncate(s.velocity + force * kDt, kMaxSpeed);
    n.position = s.position + n.velocity * kDt;
    // Walls: stop at the border, dropping the velocity component that points out of the world.
    if (n.position.x < 0.0f || n.position.x > side) {
        n.position.x = clampf(n.position.x, 0.0f, side);
        n.velocity.x = 0.0f;
    }
    if (n.position.y < 0.0f || n.position.y > side) {
        n.position.y = clampf(n.position.y, 0.0f, side);
        n.velocity.y = 0.0f;
    }
    n.wander = wander;
    n.goal = lengthSquared(s.goal - n.position) < kGoalReachedRadius * kGoalReachedRadius
                 ? newGoal(n.position, side, seed, id, tick + 1)
                 : s.goal;
    return n;
}

} // namespace throng::steer
