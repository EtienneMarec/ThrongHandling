#include "core/rng.h"
#include "core/scenario.h"
#include "sim/avoid/orca.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace throng;
using orca::HalfPlane;

namespace {

float worstViolation(const std::vector<HalfPlane>& planes, std::size_t begin, std::size_t end, Vec2 v) {
    float worst = 0.0f;
    for (std::size_t i = begin; i < end; ++i) worst = std::max(worst, planes[i].offset - dot(planes[i].normal, v));
    return worst;
}

// True if two disks, `offset` apart, `relative` closing velocity, touch within `time`: sampled every millisecond.
bool touches(Vec2 offset, Vec2 relative, float reach, float time) {
    for (float t = 0.0f; t <= time; t += 0.001f) {
        if (lengthSquared(offset - relative * t) < reach * reach) return true;
    }
    return false;
}

} // namespace

TEST_CASE("orca: the linear program matches an exhaustive search, feasible or not") {
    const float maxSpeed = 1.5f;
    std::vector<HalfPlane> scratch;
    std::uint32_t feasible = 0, infeasible = 0, broken = 0, notBest = 0, wrongFlag = 0, broken2 = 0, notBest2 = 0;
    for (std::uint32_t test = 0; test < 600; ++test) {
        auto draw = [&, k = 0u](float lo, float hi) mutable { return rng::uniform(lo, hi, 11, test, 0, k++); };
        const auto count = static_cast<std::size_t>(draw(1.0f, 13.0f));
        const std::size_t hard = test % 3 == 0 ? std::min<std::size_t>(count, 2) : 0;
        std::vector<HalfPlane> planes;
        while (planes.size() < count) {
            const Vec2 n{draw(-1.0f, 1.0f), draw(-1.0f, 1.0f)};
            const float length = std::sqrt(lengthSquared(n));
            if (length < 0.1f) continue;
            // Hard planes (walls) allow standing still; the others may ask for anything.
            const float low = -1.5f, high = planes.size() < hard ? 0.0f : (test % 2 ? 0.3f : 1.2f);
            planes.push_back({n * (1.0f / length), draw(low, high)});
        }
        const Vec2 wanted{draw(-1.5f, 1.5f), draw(-1.5f, 1.5f)};
        const orca::Solution s = orca::solve(planes, hard, wanted, maxSpeed, scratch);
        CHECK(lengthSquared(s.velocity) <= maxSpeed * maxSpeed * 1.0001f);

        // Every velocity on a grid of 1 cm/s.
        float bestDistance = 1e9f, bestWorst = 1e9f;
        for (int iy = -150; iy <= 150; ++iy) {
            for (int ix = -150; ix <= 150; ++ix) {
                const Vec2 v{static_cast<float>(ix) * 0.01f, static_cast<float>(iy) * 0.01f};
                if (lengthSquared(v) > maxSpeed * maxSpeed) continue;
                if (worstViolation(planes, 0, hard, v) > 0.0f) continue;
                const float worst = worstViolation(planes, hard, count, v);
                bestWorst = std::min(bestWorst, worst);
                if (worst <= 0.0f) bestDistance = std::min(bestDistance, std::sqrt(lengthSquared(v - wanted)));
            }
        }
        const float hardBroken = worstViolation(planes, 0, hard, s.velocity);
        const float worst = worstViolation(planes, hard, count, s.velocity);
        if (s.feasible) {
            ++feasible;
            broken += worst > 1e-3f || hardBroken > 1e-3f;
            notBest += std::sqrt(lengthSquared(s.velocity - wanted)) > bestDistance + 1e-3f;
        } else {
            ++infeasible;
            wrongFlag += bestWorst <= 0.0f;
            broken2 += hardBroken > 1e-3f;
            notBest2 += worst > bestWorst + 1e-3f;
        }
    }
    MESSAGE("feasible " << feasible << ", infeasible " << infeasible);
    CHECK(feasible > 100);
    CHECK(infeasible > 100);
    CHECK(broken == 0);
    CHECK(notBest == 0);
    CHECK(wrongFlag == 0);
    CHECK(broken2 == 0);
    CHECK(notBest2 == 0);
}

TEST_CASE("orca: two agents that both keep to their half-plane do not touch within the horizon") {
    const float reach = 0.5f, horizon = 2.0f;
    std::uint32_t touching = 0, touchingBefore = 0, tested = 0;
    for (std::uint32_t test = 0; test < 3000; ++test) {
        auto draw = [&, k = 0u](float lo, float hi) mutable { return rng::uniform(lo, hi, 12, test, 0, k++); };
        const orca::Body a{{0.0f, 0.0f}, {draw(-1.0f, 1.0f), draw(-1.0f, 1.0f)}, 0};
        const orca::Body b{{draw(-2.0f, 2.0f), draw(-2.0f, 2.0f)}, {draw(-1.0f, 1.0f), draw(-1.0f, 1.0f)}, 1};
        if (lengthSquared(b.position) < 0.26f) continue;
        ++tested;
        const HalfPlane pa = orca::agentPlane(a, b, reach, horizon, kDt), pb = orca::agentPlane(b, a, reach, horizon, kDt);
        // The point of each border closest to the current velocity: the least each agent must do.
        const Vec2 va = a.velocity + pa.normal * std::max(0.0f, pa.offset - dot(pa.normal, a.velocity));
        const Vec2 vb = b.velocity + pb.normal * std::max(0.0f, pb.offset - dot(pb.normal, b.velocity));
        touchingBefore += touches(b.position, a.velocity - b.velocity, reach, horizon);
        touching += touches(b.position, va - vb, reach - 1e-3f, horizon);
        CHECK(lengthSquared(pa.normal + pb.normal) < 1e-6f); // each pushes the other way
    }
    MESSAGE(tested << " pairs, " << touchingBefore << " on a collision course");
    CHECK(touchingBefore > 200);
    CHECK(touching == 0);
}

TEST_CASE("orca: walls stop an agent at its radius, and a flat wall does not slow one that walks along it") {
    NavGrid g;
    g.reset(20, 20, 1.0f);
    for (std::uint32_t y = 0; y < 20; ++y) g.blocked[g.index(10, y)] = y != 9 && y != 10; // a door, y in [9, 11)
    std::vector<HalfPlane> planes, scratch;
    auto solveAt = [&](Vec2 p, Vec2 wanted) {
        planes.clear();
        orca::addWallPlanes(g, p, 0.25f, 0.5f, 1.5f, planes);
        return orca::solve(planes, planes.size(), wanted, 1.5f, scratch).velocity;
    };
    // Straight at the wall, 0.45 m away: closes 0.2 m in 0.5 s.
    CHECK(solveAt({9.55f, 5.5f}, {1.5f, 0.0f}).x == doctest::Approx(0.4f).epsilon(0.001));
    // Along it, at any place between cell borders.
    for (float y = 2.0f; y < 7.0f; y += 0.07f) CHECK(solveAt({9.7f, y}, {0.0f, 1.5f}).y == doctest::Approx(1.5f));
    // Through the middle of the door: free.
    for (float x = 8.0f; x < 13.0f; x += 0.07f) CHECK(solveAt({x, 10.0f}, {1.5f, 0.0f}).x == doctest::Approx(1.5f));
    // Too close to a wall: moves away.
    CHECK(solveAt({9.9f, 5.5f}, {0.0f, 0.0f}).x < -0.2f);
}
