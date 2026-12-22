#include "sim/city/city_simd.h"

#include "sim/city/lod.h"
#include "sim/nav/city.h"

#include <algorithm>

namespace throng {

using namespace avx2;

namespace {

// Agents per update task. Smaller than in the simd version: following a route costs more than the rest.
constexpr std::size_t kUpdateChunk = 256;
constexpr std::size_t kOrcaChunk = 64; // an agent costs several times more
constexpr std::size_t kCountChunk = 1024; // counting one costs far less

} // namespace

void CitySimdSimulation::Agents::resize(std::size_t n) {
    for (auto* v : {&px, &py, &vx, &vy}) v->assign(n + kPad, 0.0f);
    id.assign(n + kPad, 0);
    cell.assign(n + kPad, 0);
}

CitySimdSimulation::CitySimdSimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method,
                                       CityAvoidance avoidance)
    : method_(method), avoidance_(avoidance), lod_(options.lod), count_(scenario.agentCount), grid_(city::generate(scenario.worldSide(), scenario.seed)) {
    side_ = static_cast<float>(grid_.width) * grid_.cellSize;
    routes_ = std::make_unique<RouteService>(grid_, method, scenario.destinations, scenario.seed, options.pathBudget,
                                             options.crowdRoutes);
    neighbors_.configure(side_, avoidance != CityAvoidance::Separation ? orca::kNeighborRadius : steer::kNeighborRadius);
    if (options.threads > 1) jobs_ = std::make_unique<JobSystem>(options.threads);
    routes_->useJobs(jobs_.get());
    workers_.resize(options.threads);

    route_.resize(count_);
    cur_.resize(count_);
    sorted_.resize(count_);
    for (std::uint32_t id = 0; id < count_; ++id) {
        routes_->spawn(id, route_[id], 0);
        cur_.px[id] = route_[id].position.x;
        cur_.py[id] = route_[id].position.y;
        cur_.id[id] = id;
        cur_.cell[id] = packCell(route_[id].position);
    }
}

void CitySimdSimulation::step() {
    if (routes_->watchesCrowd(tick_)) countCrowd();
    routes_->serve(route_, tick_);

    const std::size_t n = count_;
    const std::span<const std::uint32_t> cells(cur_.cell.data(), n);
    if (!jobs_) {
        neighbors_.buildFromCells(cells);
        gatherRange(0, n);
        updateRange(0, n, workers_[0]);
    } else {
        neighbors_.buildFromCellsParallel(cells, *jobs_,
                                          [&](std::size_t begin, std::size_t end) { gatherRange(begin, end); });
        const std::size_t chunk = avoidance_ != CityAvoidance::Separation ? kOrcaChunk : kUpdateChunk;
        const auto tasks = static_cast<std::uint32_t>((n + chunk - 1) / chunk);
        jobs_->run(tasks, [&](std::uint32_t task, std::uint32_t worker) {
            const std::size_t begin = task * chunk;
            updateRange(begin, std::min(n, begin + chunk), workers_[worker]);
        });
    }
    applyEvents();
}

void CitySimdSimulation::countCrowd() {
    const std::size_t n = count_;
    if (!jobs_) {
        for (std::size_t k = 0; k < n; ++k) routes_->countAgent(route_[cur_.id[k]], {cur_.px[k], cur_.py[k]});
    } else {
        jobs_->run(static_cast<std::uint32_t>((n + kCountChunk - 1) / kCountChunk), [&](std::uint32_t task, std::uint32_t) {
            const std::size_t begin = task * kCountChunk, end = std::min(n, begin + kCountChunk);
            for (std::size_t k = begin; k < end; ++k) routes_->countAgentShared(route_[cur_.id[k]], {cur_.px[k], cur_.py[k]});
        });
    }
    routes_->endCount();
}

void CitySimdSimulation::gatherRange(std::size_t begin, std::size_t end) {
    const std::uint32_t* order = neighbors_.items().data();
    auto copy = [&](const auto& from, auto& to) {
        for (std::size_t k = begin; k < end; ++k) to[k] = from[order[k]];
    };
    copy(cur_.px, sorted_.px);
    copy(cur_.py, sorted_.py);
    copy(cur_.vx, sorted_.vx);
    copy(cur_.vy, sorted_.vy);
    copy(cur_.id, sorted_.id);
    copy(cur_.cell, sorted_.cell);
}

void CitySimdSimulation::steerSeparation(std::size_t i, std::size_t lanes, const float* desiredX, const float* desiredY,
                                         Worker& worker, __m256& outX, __m256& outY) const {
    using namespace steer;
    const SeparationInput in{sorted_.px.data(), sorted_.py.data(), sorted_.id.data(), sorted_.cell.data(), &neighbors_};
    alignas(32) float sepX[8], sepY[8];
    std::uint64_t tested = 0;
    separation8(in, i, lanes, worker.separation, tested, sepX, sepY);
    worker.separation.tested += tested;

    // The arithmetic of CitySimulation::step, operation for operation.
    const __m256 zero = _mm256_setzero_ps();
    const __m256 signBit = splat(-0.0f);
    const __m256 vx = load(&sorted_.vx[i]), vy = load(&sorted_.vy[i]);
    const __m256 dx = load(desiredX), dy = load(desiredY);
    __m256 pushX = load(sepX), pushY = load(sepY);
    const __m256 desired2 = lengthSquared(dx, dy);
    const __m256 against = add(mul(pushX, dx), mul(pushY, dy));
    const __m256 turn = _mm256_and_ps(greater(desired2, zero), less(against, zero));
    const __m256 share = div(_mm256_xor_ps(against, signBit), desired2);
    pushX = select(turn, add(pushX, mul(mul(dy, share), splat(kKeepRight))), pushX);
    pushY = select(turn, add(pushY, mul(mul(_mm256_xor_ps(dx, signBit), share), splat(kKeepRight))), pushY);
    __m256 fx = add(mul(sub(dx, vx), splat(kWeightArrive)), mul(pushX, splat(kWeightSeparation)));
    __m256 fy = add(mul(sub(dy, vy), splat(kWeightArrive)), mul(pushY, splat(kWeightSeparation)));
    truncate(fx, fy, kMaxForce);
    outX = add(vx, mul(fx, splat(kDt)));
    outY = add(vy, mul(fy, splat(kDt)));
    truncate(outX, outY, kMaxSpeed);
}

void CitySimdSimulation::steerBodies(std::size_t i, std::size_t lanes, unsigned deciding, const float* desiredX,
                                     const float* desiredY, Worker& worker, __m256& outX, __m256& outY) const {
    // Agents are numbered by slot.
    struct Slots {
        const Agents& a;
        Vec2 position(std::uint32_t j) const { return {a.px[j], a.py[j]}; }
        Vec2 velocity(std::uint32_t j) const { return {a.vx[j], a.vy[j]}; }
        std::uint32_t id(std::uint32_t j) const { return a.id[j]; }
    };
    const Slots slots{sorted_};
    const SeparationInput in{sorted_.px.data(), sorted_.py.data(), sorted_.id.data(), sorted_.cell.data(), &neighbors_};
    alignas(32) float x[8] = {}, y[8] = {};
    for (std::size_t l = 0; l < lanes; ++l) {
        const auto k = static_cast<std::uint32_t>(i + l);
        const orca::Body body{slots.position(k), slots.velocity(k), slots.id(k)};
        if (!(deciding >> l & 1u)) {
            x[l] = body.velocity.x;
            y[l] = body.velocity.y;
            continue;
        }
        const Vec2 desired{desiredX[l], desiredY[l]};
        const lod::Level level = lod::levelAt(lod_, camera(), body.position);
        if (level.abstract) {
            const Vec2 v = desired * lod::kAbstractSpeed;
            x[l] = v.x;
            y[l] = v.y;
            continue;
        }
        const float dt = static_cast<float>(level.ticks) * kDt;
        orca::findBodies(body, slots, [&](auto&& f) {
            neighbors_.forEachNearbyRow(body.position, [&](std::uint32_t begin, std::uint32_t end) {
                for (std::uint32_t j = begin; j < end; ++j) f(j);
            });
        }, worker.body);
        const Vec2 v = avoidance_ == CityAvoidance::Mixed && orca::crowded(body, worker.body)
                           ? steer::steerVelocity(body.velocity, desired,
                                                  steer::keepRight(separationScalar(in, k, worker.separation), desired))
                           : orca::turnTowards(body.velocity, orca::chooseVelocity(grid_, body, desired, worker.body, dt), dt);
        x[l] = v.x;
        y[l] = v.y;
    }
    outX = load(x);
    outY = load(y);
}

void CitySimdSimulation::updateRange(std::size_t begin, std::size_t end, Worker& worker) {
    using namespace steer;
    const __m256 zero = _mm256_setzero_ps();
    const __m256 navCell = splat(grid_.cellSize);
    const __m256 invCell = splat(neighbors_.invCellSize());
    const __m256i lastCell = _mm256_set1_epi32(static_cast<int>(neighbors_.dim() - 1));
    const __m256i noCell = _mm256_setzero_si256();

    for (std::size_t i = begin; i < end; i += 8) {
        const std::size_t lanes = std::min<std::size_t>(8, end - i);
        const unsigned laneMask = (1u << lanes) - 1u;

        // Desired velocities, one agent at a time: each follows its own route.
        alignas(32) float desiredX[8] = {}, desiredY[8] = {}, goalX[8] = {}, goalY[8] = {};
        unsigned walking = 0; // lanes with a route
        unsigned deciding = laneMask;
        if (lod_.on()) {
            deciding = 0;
            for (std::size_t l = 0; l < lanes; ++l) {
                const Vec2 p{sorted_.px[i + l], sorted_.py[i + l]};
                if (lod::levelAt(lod_, camera(), p).decides(tick_, sorted_.id[i + l])) deciding |= 1u << l;
            }
        }
        for (std::size_t l = 0; l < lanes; ++l) {
            Route& r = route_[sorted_.id[i + l]];
            if (r.waiting()) continue;
            bool lost = false;
            const Vec2 d = !(deciding >> l & 1u) ? Vec2{} : routes_->desiredVelocity(r, {sorted_.px[i + l], sorted_.py[i + l]}, lost);
            if (lost) {
                worker.events.push_back({sorted_.id[i + l], static_cast<std::uint32_t>(i + l), EventKind::Lost});
                continue;
            }
            walking |= 1u << l;
            desiredX[l] = d.x;
            desiredY[l] = d.y;
            const Vec2 goal = routes_->goal(r);
            goalX[l] = goal.x;
            goalY[l] = goal.y;
        }

        const __m256 px = load(&sorted_.px[i]), py = load(&sorted_.py[i]);
        __m256 nvx, nvy;
        if (avoidance_ != CityAvoidance::Separation) steerBodies(i, lanes, deciding, desiredX, desiredY, worker, nvx, nvy);
        else steerSeparation(i, lanes, desiredX, desiredY, worker, nvx, nvy);
        const __m256 npx = add(px, mul(nvx, splat(kDt)));
        const __m256 npy = add(py, mul(nvy, splat(kDt)));

        store(&cur_.px[i], npx);
        store(&cur_.py[i], npy);
        store(&cur_.vx[i], nvx);
        store(&cur_.vy[i], nvy);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(&cur_.id[i]),
                            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(&sorted_.id[i])));
        const __m256i cx = _mm256_min_epi32(_mm256_max_epi32(_mm256_cvttps_epi32(mul(npx, invCell)), noCell), lastCell);
        const __m256i cy = _mm256_min_epi32(_mm256_max_epi32(_mm256_cvttps_epi32(mul(npy, invCell)), noCell), lastCell);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(&cur_.cell[i]), _mm256_or_si256(cx, _mm256_slli_epi32(cy, 16)));

        // Walls. An agent that stays in its navigation cell, which is open, meets none; the others (a few in a
        // hundred at walking speed) take the scalar path. The sign test catches a step out of the world, which
        // truncation would put back in cell 0.
        const __m256i sameX = _mm256_cmpeq_epi32(_mm256_cvttps_epi32(div(npx, navCell)), _mm256_cvttps_epi32(div(px, navCell)));
        const __m256i sameY = _mm256_cmpeq_epi32(_mm256_cvttps_epi32(div(npy, navCell)), _mm256_cvttps_epi32(div(py, navCell)));
        const __m256 inside = _mm256_and_ps(_mm256_cmp_ps(npx, zero, _CMP_GE_OQ), _mm256_cmp_ps(npy, zero, _CMP_GE_OQ));
        const __m256 same = _mm256_and_ps(inside, _mm256_castsi256_ps(_mm256_and_si256(sameX, sameY)));
        for (unsigned m = ~static_cast<unsigned>(_mm256_movemask_ps(same)) & laneMask; m != 0; m &= m - 1) {
            const std::size_t k = i + _tzcnt_u32(m);
            Vec2 velocity{cur_.vx[k], cur_.vy[k]};
            const Vec2 p = routes_->moveWithWalls({sorted_.px[k], sorted_.py[k]}, {cur_.px[k], cur_.py[k]}, velocity);
            cur_.px[k] = p.x;
            cur_.py[k] = p.y;
            cur_.vx[k] = velocity.x;
            cur_.vy[k] = velocity.y;
            cur_.cell[k] = packCell(p);
        }

        // Arrival and progress, on the new positions.
        const __m256 toGoal2 = lengthSquared(sub(load(goalX), load(&cur_.px[i])), sub(load(goalY), load(&cur_.py[i])));
        const auto near = static_cast<unsigned>(_mm256_movemask_ps(less(toGoal2, splat(kPlaceRadius * kPlaceRadius))));
        for (std::size_t l = 0; l < lanes; ++l) {
            const std::size_t k = i + l;
            const std::uint32_t id = sorted_.id[k];
            Route& r = route_[id];
            const Vec2 p{cur_.px[k], cur_.py[k]};
            if (!(walking >> l & 1u)) {
                r.position = p; // the path service starts its search from here
            } else if (near >> l & 1u) {
                worker.events.push_back({id, static_cast<std::uint32_t>(k), EventKind::Arrived});
            } else if (tick_ + 1 - r.checkTick >= kProgressTicks) {
                if (lengthSquared(p - r.checkpoint) < kMinProgress * kMinProgress) {
                    r.position = p;
                    worker.events.push_back({id, static_cast<std::uint32_t>(k), EventKind::GivenUp});
                } else {
                    r.checkpoint = p;
                    r.checkTick = tick_ + 1;
                }
            }
        }
    }
}

void CitySimdSimulation::applyEvents() {
    events_.clear();
    for (Worker& w : workers_) {
        neighborTests_ += w.separation.tested + w.body.tested;
        w.separation.tested = w.body.tested = 0;
        events_.insert(events_.end(), w.events.begin(), w.events.end());
        w.events.clear();
    }
    // The reference asks for the routes of lost agents during its update, then handles arrivals and progress in a
    // second pass. An agent has at most one event, so the order is total.
    std::sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) {
        const bool lostA = a.kind == EventKind::Lost, lostB = b.kind == EventKind::Lost;
        return lostA != lostB ? lostA : a.id < b.id;
    });
    ++tick_;
    for (const Event& e : events_) {
        Route& r = route_[e.id];
        if (e.kind == EventKind::Lost) {
            routes_->replan(e.id, r, tick_ - 1); // asked during the tick, not after it
        } else if (e.kind == EventKind::GivenUp) {
            routes_->giveUp(e.id, r, tick_);
        } else {
            routes_->arrive(e.id, r, tick_);
            cur_.px[e.slot] = r.position.x;
            cur_.py[e.slot] = r.position.y;
            cur_.vx[e.slot] = cur_.vy[e.slot] = 0.0f;
            cur_.cell[e.slot] = packCell(r.position);
        }
    }
}

void CitySimdSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(count_);
    for (std::size_t i = 0; i < count_; ++i) {
        out[cur_.id[i]] = {cur_.id[i], {cur_.px[i], cur_.py[i]}, {cur_.vx[i], cur_.vy[i]}};
    }
}

} // namespace throng
