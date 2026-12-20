#include "sim/soa/soa_sim.h"

#include "core/clock.h"

namespace throng {

namespace {

template <typename T>
void gather(const std::vector<T>& from, std::span<const std::uint32_t> order, std::vector<T>& to) {
    for (std::size_t k = 0; k < order.size(); ++k) to[k] = from[order[k]];
}

} // namespace

SoaSimulation::SoaSimulation(const ScenarioConfig& scenario) : side_(scenario.worldSide()), seed_(scenario.seed) {
    const std::uint32_t n = scenario.agentCount;
    cur_.resize(n);
    sorted_.resize(n);
    for (std::uint32_t id = 0; id < n; ++id) {
        const steer::AgentState s = steer::spawn(side_, seed_, id);
        cur_.position[id] = s.position;
        cur_.velocity[id] = s.velocity;
        cur_.goal[id] = s.goal;
        cur_.wander[id] = s.wander;
        cur_.id[id] = id;
    }
}

void SoaSimulation::step() {
    // 1. Counting sort by cell, then copy every field into that order (one pass per array, streaming).
    grid_.build(cur_.position, side_, steer::kNeighborRadius);
    const std::span<const std::uint32_t> order = grid_.items();
    gather(cur_.position, order, sorted_.position);
    gather(cur_.velocity, order, sorted_.velocity);
    gather(cur_.goal, order, sorted_.goal);
    gather(cur_.wander, order, sorted_.wander);
    gather(cur_.id, order, sorted_.id);

    // 2. Update in cell order. Reads only `sorted_`, writes the next state into `cur_` at the same slot, so `cur_`
    //    ends the tick in this tick's cell order (the next sort then moves few agents).
    const std::vector<Vec2>& pos = sorted_.position;
    const std::vector<std::uint32_t>& ids = sorted_.id;
    std::uint64_t tested = 0;
    for (std::size_t i = 0; i < pos.size(); ++i) {
        const Vec2 self = pos[i];
        scratch_.clear();
        grid_.forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) {
            tested += end - begin;
            for (std::uint32_t j = begin; j < end; ++j) {
                Vec2 term;
                if (steer::separationTerm(self, pos[j], term)) scratch_.push_back({ids[j], term});
            }
        });
        const steer::AgentState s{self, sorted_.velocity[i], sorted_.goal[i], sorted_.wander[i]};
        const steer::AgentState n = steer::integrate(s, sumInIdOrder(scratch_), side_, seed_, ids[i], tick_);
        cur_.position[i] = n.position;
        cur_.velocity[i] = n.velocity;
        cur_.goal[i] = n.goal;
        cur_.wander[i] = n.wander;
        cur_.id[i] = ids[i];
    }
    neighborTests_ += tested;
    ++tick_;
}

SoaSimulation::PhaseNs SoaSimulation::stepPhased() {
    PhaseNs t;
    std::int64_t mark = nowNs();
    auto lap = [&mark](std::int64_t& into) {
        const std::int64_t now = nowNs();
        into = now - mark;
        mark = now;
    };

    grid_.build(cur_.position, side_, steer::kNeighborRadius);
    lap(t.sort);

    const std::span<const std::uint32_t> order = grid_.items();
    gather(cur_.position, order, sorted_.position);
    gather(cur_.velocity, order, sorted_.velocity);
    gather(cur_.goal, order, sorted_.goal);
    gather(cur_.wander, order, sorted_.wander);
    gather(cur_.id, order, sorted_.id);
    lap(t.gather);

    const std::vector<Vec2>& pos = sorted_.position;
    const std::vector<std::uint32_t>& ids = sorted_.id;
    const std::size_t n = pos.size();
    terms_.clear();
    termEnd_.resize(n);
    std::uint64_t tested = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 self = pos[i];
        grid_.forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) {
            tested += end - begin;
            for (std::uint32_t j = begin; j < end; ++j) {
                Vec2 term;
                if (steer::separationTerm(self, pos[j], term)) terms_.push_back({ids[j], term});
            }
        });
        termEnd_[i] = static_cast<std::uint32_t>(terms_.size());
    }
    lap(t.search);

    separation_.resize(n);
    for (std::size_t i = 0, begin = 0; i < n; begin = termEnd_[i], ++i) {
        separation_[i] = sumInIdOrder(std::span<NeighborTerm>(terms_.data() + begin, terms_.data() + termEnd_[i]));
    }
    lap(t.sum);

    for (std::size_t i = 0; i < n; ++i) {
        const steer::AgentState s{pos[i], sorted_.velocity[i], sorted_.goal[i], sorted_.wander[i]};
        const steer::AgentState next = steer::integrate(s, separation_[i], side_, seed_, ids[i], tick_);
        cur_.position[i] = next.position;
        cur_.velocity[i] = next.velocity;
        cur_.goal[i] = next.goal;
        cur_.wander[i] = next.wander;
        cur_.id[i] = ids[i];
    }
    lap(t.integrate);

    neighborTests_ += tested;
    ++tick_;
    return t;
}

std::int64_t SoaSimulation::timeWanderDraws() const {
    const std::int64_t start = nowNs();
    float sink = 0.0f;
    for (const std::uint32_t id : cur_.id) {
        sink += rng::uniform(-1.0f, 1.0f, seed_, id, tick_, steer::kWanderX);
        sink += rng::uniform(-1.0f, 1.0f, seed_, id, tick_, steer::kWanderY);
    }
    const std::int64_t elapsed = nowNs() - start;
    volatile float keep = sink; // keeps the draws from being optimized away
    (void)keep;
    return elapsed;
}

std::int64_t SoaSimulation::timeDistanceTestsOnly() const {
    const std::int64_t start = nowNs();
    const std::vector<Vec2>& pos = sorted_.position;
    std::uint32_t inRange = 0;
    for (std::size_t i = 0; i < pos.size(); ++i) {
        const Vec2 self = pos[i];
        grid_.forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) {
            for (std::uint32_t j = begin; j < end; ++j) {
                const float d2 = lengthSquared(self - pos[j]);
                inRange += (d2 > 0.0f) & (d2 < steer::kNeighborRadius2);
            }
        });
    }
    const std::int64_t elapsed = nowNs() - start;
    volatile std::uint32_t keep = inRange;
    (void)keep;
    return elapsed;
}

void SoaSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(cur_.id.size());
    for (std::size_t i = 0; i < cur_.id.size(); ++i) {
        out[cur_.id[i]] = {cur_.id[i], cur_.position[i], cur_.velocity[i]};
    }
}

} // namespace throng
