#include "sim/village/world.h"

#include "core/fingerprint.h"

#include <algorithm>
#include <cmath>

namespace throng::village {

World::World(std::uint32_t villages, const ScenarioConfig& each, const RunOptions& options, MindKind mind, float playerSpeed, bool everyone)
    : jobs_(options.threads), everyone_(everyone), side_(0.0f), step_(playerSpeed * kDt) {
    RunOptions o = options;
    o.jobs = &jobs_;
    o.away = !everyone;
    for (std::uint32_t v = 0; v < villages; ++v) {
        ScenarioConfig s = each;
        s.seed = each.seed * 1000 + v;
        villages_.push_back(std::make_unique<VillageSimulation>(s, o, mind));
    }
    side_ = villages_.front()->worldSide();
}

// The loop is unrolled: along x, village v covers [v * pitch, v * pitch + side], and the last one is followed by the first.
Vec2 World::playerFrom(std::uint32_t v) const {
    const double pitch = side_ + kVillageGap, loop = pitch * villageCount();
    double x = std::fmod(static_cast<double>(step_) * tick_, loop) - pitch * v; // starts at the corner of village 0
    if (x > loop * 0.5) x -= loop;
    if (x < -loop * 0.5) x += loop;
    return {static_cast<float>(x), side_ * 0.5f};
}

float World::distance(std::uint32_t v) const {
    const float x = playerFrom(v).x;
    return std::max({0.0f, -x, x - side_});
}

std::uint32_t World::switchVillages() {
    std::uint32_t changed = 0;
    for (std::uint32_t v = 0; v < villageCount(); ++v) {
        VillageSimulation& s = *villages_[v];
        const float d = distance(v);
        if (!everyone_ && (s.away() ? d < kNearDistance : d > kFarDistance)) {
            s.setAway(!s.away());
            ++changed;
        }
        if (!s.away()) s.setCamera(playerFrom(v));
    }
    return changed;
}

void World::step() {
    away_.clear();
    for (std::uint32_t v = 0; v < villageCount(); ++v) {
        if (villages_[v]->away()) away_.push_back(v);
        else villages_[v]->step();
    }
    jobs_.run(static_cast<std::uint32_t>(away_.size()), [&](std::uint32_t task, std::uint32_t) { villages_[away_[task]]->step(); });
    ++tick_;
}

std::uint64_t World::stateHash() const {
    Fnv1a64 h;
    for (const auto& v : villages_) {
        const std::uint64_t one = v->stateHash();
        h.u32(static_cast<std::uint32_t>(one));
        h.u32(static_cast<std::uint32_t>(one >> 32));
    }
    return h.value();
}

} // namespace throng::village
