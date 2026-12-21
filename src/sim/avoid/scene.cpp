#include "sim/avoid/scene.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <cmath>

namespace throng {

namespace {

// Streams, added to steer::kSceneBase.
constexpr std::uint32_t kPickCell = 0;
constexpr std::uint32_t kJitterX = 1;
constexpr std::uint32_t kJitterY = 2;

constexpr float kJitter = 0.2f; // m around the center of a 1 m cell: two agents start at least 0.6 m apart
constexpr float kFinishRadius = 1.0f;
// DoorTurns. The time and the radius were chosen on other seeds than those of the results (docs/journal.md).
constexpr std::uint32_t kOpenTicks = 1200; // longest time open to one group while the other waits
constexpr float kClearance = 1.0f;  // m past the wall that those who come through must leave before it opens again
constexpr float kWayOut = 1.5f;     // m from the door's axis kept free by those who wait
constexpr float kWaitRadius = 5.0f; // m from the door where they want to stand
constexpr float kQueueDistance = 3.0f; // m from the wall, where agents from the wrong side join their queue
constexpr float kQueueOffset = 1.0f;   // m from the door's axis
constexpr float kCircleRadius = 20.0f, kCircleCenter = 32.0f;
constexpr std::uint32_t kCircleCapacity = 200; // 0.63 m apart on the circle

void wallRect(NavGrid& g, std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1) {
    for (std::uint32_t y = y0; y < y1; ++y)
        for (std::uint32_t x = x0; x < x1; ++x) g.blocked[g.index(x, y)] = 1;
}

NavGrid walledGrid(std::uint32_t width, std::uint32_t height) {
    NavGrid g;
    g.reset(width, height, 1.0f);
    wallRect(g, 0, 0, width, 1);
    wallRect(g, 0, height - 1, width, height);
    wallRect(g, 0, 0, 1, height);
    wallRect(g, width - 1, 0, width, height);
    return g;
}

// Adds `count` agents on distinct cells of [x0, x1) x [y0, y1), drawn from the seed.
void addGroup(Scene& s, std::uint32_t count, std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1,
              float direction, float finishX, std::uint64_t seed) {
    std::vector<std::uint32_t> cells;
    for (std::uint32_t y = y0; y < y1; ++y)
        for (std::uint32_t x = x0; x < x1; ++x) cells.push_back(s.grid.index(x, y));
    for (std::uint32_t k = 0; k < count; ++k) {
        const auto id = static_cast<std::uint32_t>(s.agents.size());
        const auto left = static_cast<std::uint32_t>(cells.size()) - k;
        const std::uint64_t r = rng::bits(seed, id, 0, steer::kSceneBase + kPickCell) >> 32;
        std::swap(cells[k], cells[k + static_cast<std::uint32_t>((r * left) >> 32)]);
        SceneAgent a;
        a.start = s.grid.center(cells[k]) +
                  Vec2{rng::uniform(-kJitter, kJitter, seed, id, 0, steer::kSceneBase + kJitterX),
                       rng::uniform(-kJitter, kJitter, seed, id, 0, steer::kSceneBase + kJitterY)};
        a.direction = direction;
        a.finish = {finishX, a.start.y};
        if (s.hasDoor()) {
            // Straight to the nearest point of the near side of the door, then straight on.
            const float doorX = direction > 0.0f ? kDoorWallX : kDoorWallX + 1.0f;
            const float doorY = s.doorTarget(direction, a.start.y);
            a.pathLength = std::sqrt(lengthSquared(Vec2{doorX, doorY} - a.start)) + std::fabs(finishX - doorX);
        } else {
            a.pathLength = std::fabs(finishX - a.start.x);
        }
        s.agents.push_back(a);
    }
}

// Cosine and sine from their series: the same bits on every platform, which the standard library does not promise.
void cosSin(double angle, double& c, double& s) {
    c = 0.0;
    s = 0.0;
    double term = 1.0; // angle^k / k!
    for (int k = 0; k < 40; ++k) {
        const double sign = (k / 2) % 2 == 0 ? 1.0 : -1.0;
        (k % 2 == 0 ? c : s) += sign * term;
        term *= angle / (k + 1);
    }
}

} // namespace

std::uint32_t sceneCapacity(SceneKind kind) {
    switch (kind) {
    case SceneKind::Crossing: return 400;     // 200 cells per group
    case SceneKind::Door: return 400;         // one room
    case SceneKind::DoorBothWays:
    case SceneKind::DoorLanes:
    case SceneKind::DoorTurns: return 800;    // two rooms
    case SceneKind::Circle: return kCircleCapacity;
    case SceneKind::None: break;
    }
    return 0;
}

Scene makeScene(SceneKind kind, std::uint32_t agents, std::uint64_t seed) {
    Scene s;
    s.kind = kind;
    if (kind == SceneKind::Crossing) {
        s.grid = walledGrid(62, 12);
        addGroup(s, agents - agents / 2, 1, 1, 21, 11, 1.0f, 51.0f, seed);
        addGroup(s, agents / 2, 41, 1, 61, 11, -1.0f, 11.0f, seed);
    } else if (s.hasDoor()) {
        s.grid = walledGrid(43, 22);
        const auto wall = static_cast<std::uint32_t>(kDoorWallX);
        wallRect(s.grid, wall, 1, wall + 1, static_cast<std::uint32_t>(kDoorLow));
        wallRect(s.grid, wall, static_cast<std::uint32_t>(kDoorHigh), wall + 1, 21);
        if (kind == SceneKind::DoorTurns) {
            s.closedGrid = s.grid;
            wallRect(s.closedGrid, wall, 1, wall + 1, 21);
        }
        const std::uint32_t back = s.bothWays() ? agents / 2 : 0;
        addGroup(s, agents - back, 1, 1, 21, 21, 1.0f, 32.0f, seed);
        addGroup(s, back, 22, 1, 42, 21, -1.0f, 11.0f, seed);
    } else if (kind == SceneKind::Circle) {
        s.grid.reset(64, 64, 1.0f);
        const Vec2 center{kCircleCenter, kCircleCenter};
        for (std::uint32_t id = 0; id < agents; ++id) {
            double c = 0.0, sn = 0.0;
            cosSin(6.283185307179586 * id / agents, c, sn);
            // Up to 1 m outwards: without it the scene is perfectly symmetric and no seed changes it.
            const float radius = kCircleRadius + rng::uniform01(seed, id, 0, steer::kSceneBase + kJitterX);
            const Vec2 out{static_cast<float>(c), static_cast<float>(sn)};
            SceneAgent a;
            a.start = center + out * radius;
            a.finish = center - out * radius;
            a.pathLength = 2.0f * radius - kFinishRadius;
            s.agents.push_back(a);
        }
    }
    return s;
}

float Scene::doorTarget(float direction, float y) const {
    float low = kDoorLow, high = kDoorHigh;
    if (kind == SceneKind::DoorLanes) {
        // Right of +x is -y, as in steer::keepRight.
        const float middle = 0.5f * (kDoorLow + kDoorHigh);
        if (direction > 0.0f) high = middle;
        else low = middle;
    }
    return steer::clampf(y, low + kAgentRadius, high - kAgentRadius);
}

namespace {

constexpr float kDoorMiddle = 0.5f * (kDoorLow + kDoorHigh);

// On the near side of the wall. The door is [21, 22): x = 22 is still the near side of the group that walks to -x.
bool nearSide(float direction, Vec2 p) { return direction > 0.0f ? p.x < kDoorWallX : p.x >= kDoorWallX + 1.0f; }
// m left to walk to the wall; negative past its near face.
float beforeWall(float direction, Vec2 p) { return direction > 0.0f ? kDoorWallX - p.x : p.x - (kDoorWallX + 1.0f); }

// Agents that wait for their turn stand around the door at kWaitRadius, off the way out of the others.
Vec2 waitingVelocity(float direction, Vec2 p) {
    const Vec2 mouth{direction > 0.0f ? kDoorWallX : kDoorWallX + 1.0f, kDoorMiddle};
    const float side = p.y < kDoorMiddle ? -1.0f : 1.0f;
    if (std::fabs(p.y - kDoorMiddle) < kWayOut) return {0.0f, side * steer::kMaxSpeed}; // in the way out: aside first
    const Vec2 to = mouth - p;
    const float distance = std::sqrt(lengthSquared(to)); // at least kWayOut
    // Closer or farther, at full speed from one meter off.
    const float speed = steer::kMaxSpeed * steer::clampf(distance - kWaitRadius, -1.0f, 1.0f);
    return to * (speed / distance);
}

} // namespace

void Scene::updateGate(DoorGate& gate, std::uint32_t tick, std::span<const std::uint32_t> present,
                       std::span<const Vec2> positions) const {
    if (kind != SceneKind::DoorTurns) return;
    std::uint32_t waitingHere = 0, waitingThere = 0;
    bool empty = true;
    for (std::size_t k = 0; k < present.size(); ++k) {
        const float direction = agents[present[k]].direction;
        const Vec2 p = positions[k];
        if (nearSide(direction, p)) ++(direction == gate.direction ? waitingHere : waitingThere);
        // In the door, or just out of it. Those who wait do not count: they could keep the door closed forever.
        else if (beforeWall(direction, p) > -(1.0f + kClearance) && p.y >= kDoorLow && p.y < kDoorHigh) empty = false;
    }
    if (!gate.closing) {
        gate.closing = waitingThere > 0 && (waitingHere == 0 || tick - gate.openedAt >= kOpenTicks);
    }
    if (gate.closing && empty) gate = {-gate.direction, false, tick};
}

bool Scene::mayPass(const SceneAgent& a, Vec2 p, const DoorGate& gate) const {
    if (kind != SceneKind::DoorTurns || gate.openTo(a.direction)) return true;
    if (!nearSide(a.direction, p)) return true;
    // Closing: those about to step into the door go on, everybody else waits.
    return a.direction == gate.direction && beforeWall(a.direction, p) < kAgentRadius && p.y > kDoorLow && p.y < kDoorHigh;
}

const NavGrid& Scene::walls(const SceneAgent& a, Vec2 p, const DoorGate& gate) const {
    if (kind != SceneKind::DoorTurns) return grid;
    // The far side of one group is the near side of the other.
    return nearSide(-a.direction, p) || !mayPass(a, p, gate) ? closedGrid : grid;
}

Vec2 Scene::desiredVelocity(const SceneAgent& a, Vec2 p, const DoorGate& gate) const {
    Vec2 to{a.direction, 0.0f};
    if (kind == SceneKind::Circle) {
        to = a.finish - p;
    } else if (hasDoor()) {
        if (nearSide(a.direction, p)) {
            if (!mayPass(a, p, gate)) return waitingVelocity(a.direction, p);
            Vec2 target{kDoorWallX + 0.5f, doorTarget(a.direction, p.y)};
            if (kind == SceneKind::DoorLanes) {
                // Keep right in the queue too: from the other side of the door's axis, first come to this side at some
                // distance from the wall. Otherwise the queue closes the way out of those who come through.
                const float middle = 0.5f * (kDoorLow + kDoorHigh);
                const float ownSide = (middle - p.y) * a.direction; // m into the side this group keeps to
                if (ownSide < kAgentRadius) {
                    const float wall = a.direction > 0.0f ? kDoorWallX : kDoorWallX + 1.0f;
                    target = {wall - a.direction * kQueueDistance, middle - a.direction * kQueueOffset};
                }
            }
            to = target - p;
        }
    }
    const float d2 = lengthSquared(to);
    if (!(d2 > 0.0f)) return {0.0f, 0.0f};
    return to * (steer::kMaxSpeed / std::sqrt(d2));
}

bool Scene::finished(const SceneAgent& a, Vec2 p) const {
    if (kind == SceneKind::Circle) return lengthSquared(a.finish - p) < kFinishRadius * kFinishRadius;
    return a.direction > 0.0f ? p.x >= a.finish.x : p.x <= a.finish.x;
}

} // namespace throng
