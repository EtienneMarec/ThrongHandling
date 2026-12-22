#include "bench/scene_metrics.h"

#include "sim/city/route_service.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <cmath>

namespace throng {

namespace {

// Nearest rank, as in core/stats.h.
template <typename T>
T percentile(const std::vector<T>& sorted, double percent) {
    const auto rank = static_cast<std::size_t>(std::ceil(percent / 100.0 * static_cast<double>(sorted.size())));
    return sorted[std::max<std::size_t>(rank, 1) - 1];
}

} // namespace

SceneMetrics::SceneMetrics(const Scene& scene) : scene_(scene), depthBins_(kDepthBins + 1, 0) {
    const std::size_t n = scene.agents.size();
    for (const SceneAgent& a : scene.agents) checkpoint_.push_back(a.start);
    stuckPeriods_.assign(n, 0);
    finishTick_.assign(n, 0);
    doorTick_.assign(n, 0);
    lastVelocity_.assign(n, {0.0f, 0.0f}); // agents start at rest
}

void SceneMetrics::add(std::uint32_t tick, std::span<const Vec2> positions, std::span<const Vec2> velocities,
                       std::span<const std::uint32_t> finishTicks) {
    present_.clear();
    for (std::size_t id = 0; id < positions.size(); ++id) {
        const Vec2 p = positions[id];
        if (scene_.hasDoor() && doorTick_[id] == 0) {
            const float middle = kDoorWallX + 0.5f;
            if (scene_.agents[id].direction > 0.0f ? p.x >= middle : p.x <= middle) doorTick_[id] = tick;
        }
        if (finishTicks[id] <= tick) {
            finishTick_[id] = finishTicks[id];
            continue;
        }
        present_.push_back(p);
        speedChange_ += std::sqrt(static_cast<double>(lengthSquared(velocities[id] - lastVelocity_[id])));
        lastVelocity_[id] = velocities[id];
        if (tick % kProgressTicks == 0) {
            if (lengthSquared(p - checkpoint_[id]) < kMinProgress * kMinProgress) ++stuckPeriods_[id];
            checkpoint_[id] = p;
        }
    }
    agentTicks_ += present_.size();
    constexpr float touch = 2.0f * kAgentRadius;
    for (std::size_t i = 0; i < present_.size(); ++i) {
        for (std::size_t j = i + 1; j < present_.size(); ++j) {
            const float d2 = lengthSquared(present_[i] - present_[j]);
            if (d2 >= touch * touch) continue;
            const float depth = touch - std::sqrt(d2);
            ++pairs_;
            ++depthBins_[std::min(kDepthBins, static_cast<std::uint32_t>(depth * 10000.0f))];
            depthMax_ = std::max(depthMax_, depth);
        }
    }
}

SceneReport SceneMetrics::report() const {
    SceneReport r;
    const double n = static_cast<double>(finishTick_.size());
    std::vector<double> ratios;
    for (std::size_t id = 0; id < finishTick_.size(); ++id) {
        if (finishTick_[id] == 0) continue;
        const double shortest = scene_.agents[id].pathLength / steer::kMaxSpeed;
        ratios.push_back(finishTick_[id] * static_cast<double>(kDt) / shortest);
    }
    std::sort(ratios.begin(), ratios.end());
    r.finishedShare = static_cast<double>(ratios.size()) / n;
    if (!ratios.empty()) {
        r.timeRatioP50 = percentile(ratios, 50.0);
        r.timeRatioP95 = percentile(ratios, 95.0);
    }
    if (agentTicks_ > 0) r.overlapsPerAgentTick = 2.0 * static_cast<double>(pairs_) / static_cast<double>(agentTicks_);
    if (agentTicks_ > 0) r.meanAcceleration = speedChange_ / static_cast<double>(agentTicks_) * kTicksPerSecond;
    if (pairs_ > 0) {
        const auto rank = static_cast<std::uint64_t>(std::ceil(0.99 * static_cast<double>(pairs_)));
        std::uint64_t seen = 0;
        for (std::uint32_t b = 0; b <= kDepthBins; ++b) {
            seen += depthBins_[b];
            if (seen >= rank) {
                r.depthP99 = std::min((b + 1) * 1e-4, static_cast<double>(depthMax_)); // upper edge of the bin
                break;
            }
        }
        r.depthMax = depthMax_;
    }
    std::vector<std::uint32_t> door;
    for (const std::uint32_t t : doorTick_) {
        if (t != 0) door.push_back(t);
    }
    std::sort(door.begin(), door.end());
    r.doorPassages = static_cast<std::uint32_t>(door.size());
    if (door.size() >= 10) {
        const std::size_t lo = door.size() / 10, hi = door.size() - 1 - door.size() / 10;
        if (door[hi] > door[lo]) r.doorFlow = static_cast<double>(hi - lo) * kTicksPerSecond / (door[hi] - door[lo]);
    }
    std::uint32_t stuck = 0;
    for (const std::uint32_t periods : stuckPeriods_) {
        r.stuckEvents += periods;
        stuck += periods > 0;
    }
    r.stuckShare = stuck / n;
    return r;
}

void TileMap::add(const std::vector<AgentSnapshot>& agents, float side) {
    if (width_ == 0) {
        width_ = static_cast<std::uint32_t>(std::ceil(side / kTile));
        count_.assign(static_cast<std::size_t>(width_) * width_, 0);
    }
    ++samples_;
    for (const AgentSnapshot& a : agents) {
        const auto tile = [&](float v) { return std::min(width_ - 1, static_cast<std::uint32_t>(std::max(0.0f, v) / kTile)); };
        ++count_[static_cast<std::size_t>(tile(a.position.y)) * width_ + tile(a.position.x)];
    }
}

double TileMap::mean(std::uint32_t x, std::uint32_t y) const {
    return samples_ == 0 ? 0.0 : static_cast<double>(count_[static_cast<std::size_t>(y) * width_ + x]) / samples_;
}

void OverlapCounter::add(const std::vector<AgentSnapshot>& agents, float side) {
    constexpr float touch = 2.0f * kAgentRadius;
    positions_.clear();
    for (const AgentSnapshot& a : agents) positions_.push_back(a.position);
    grid_.build(positions_, side, touch);
    agentTicks_ += agents.size();
    for (std::uint32_t i = 0; i < positions_.size(); ++i) {
        grid_.forEachNearbyCell(positions_[i], [&](std::span<const std::uint32_t> cell) {
            for (const std::uint32_t j : cell) {
                const float d2 = lengthSquared(positions_[i] - positions_[j]);
                if (j > i && d2 < touch * touch) depths_.push_back(touch - std::sqrt(d2));
            }
        });
    }
}

double OverlapCounter::perAgentTick() const {
    return agentTicks_ == 0 ? 0.0 : 2.0 * static_cast<double>(depths_.size()) / static_cast<double>(agentTicks_);
}

double OverlapCounter::depthP99() {
    if (depths_.empty()) return 0.0;
    const auto at = static_cast<std::ptrdiff_t>(std::ceil(0.99 * static_cast<double>(depths_.size()))) - 1;
    std::nth_element(depths_.begin(), depths_.begin() + at, depths_.end());
    return depths_[static_cast<std::size_t>(at)];
}

} // namespace throng
