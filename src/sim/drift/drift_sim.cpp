#include "sim/drift/drift_sim.h"

#include "core/rng.h"

#include <cmath>

namespace throng {

namespace {

// RNG streams used at spawn (tick 0). Stream ids are never reused for another purpose.
enum Stream : std::uint32_t {
    kSpawnX = 1,
    kSpawnY = 2,
    kSpeed = 3,
    kDirectionBase = 100, // kDirectionBase + 2*attempt (+1 for y)
};

constexpr float kMinSpeed = 1.0f; // m/s
constexpr float kMaxSpeed = 1.5f;

// Random direction without trigonometry: rejection sampling in the unit disk.
// Deterministic because every attempt reads its own stream.
Vec2 randomDirection(std::uint64_t seed, std::uint32_t id) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const float x = rng::uniform(-1.0f, 1.0f, seed, id, 0, kDirectionBase + 2 * attempt);
        const float y = rng::uniform(-1.0f, 1.0f, seed, id, 0, kDirectionBase + 2 * attempt + 1);
        const float len2 = x * x + y * y;
        if (len2 > 0.01f && len2 <= 1.0f) {
            const float inv = 1.0f / std::sqrt(len2);
            return {x * inv, y * inv};
        }
    }
}

// Reflect one coordinate into [0, side].
void bounce(float& p, float& v, float side) {
    if (p < 0.0f) {
        p = -p;
        v = -v;
    } else if (p > side) {
        p = side - (p - side);
        v = -v;
    }
}

} // namespace

DriftSimulation::DriftSimulation(const ScenarioConfig& scenario) : side_(scenario.worldSide()) {
    const std::uint32_t n = scenario.agentCount;
    positions_.resize(n);
    velocities_.resize(n);
    for (std::uint32_t id = 0; id < n; ++id) {
        positions_[id] = {rng::uniform(0.0f, side_, scenario.seed, id, 0, kSpawnX),
                          rng::uniform(0.0f, side_, scenario.seed, id, 0, kSpawnY)};
        const float speed = rng::uniform(kMinSpeed, kMaxSpeed, scenario.seed, id, 0, kSpeed);
        velocities_[id] = randomDirection(scenario.seed, id) * speed;
    }
}

void DriftSimulation::step() {
    const std::size_t n = positions_.size();
    for (std::size_t i = 0; i < n; ++i) {
        Vec2 p = positions_[i] + velocities_[i] * kDt;
        Vec2 v = velocities_[i];
        bounce(p.x, v.x, side_);
        bounce(p.y, v.y, side_);
        positions_[i] = p;
        velocities_[i] = v;
    }
    ++tick_;
}

void DriftSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(positions_.size());
    for (std::uint32_t id = 0; id < positions_.size(); ++id) {
        out[id] = {id, positions_[id], velocities_[id]};
    }
}

} // namespace throng
