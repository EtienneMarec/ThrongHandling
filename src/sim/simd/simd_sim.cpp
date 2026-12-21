#include "sim/simd/simd_sim.h"

#include "sim/simd/separation8.h"

#include <algorithm>
#include <span>

namespace throng {

using namespace avx2;

namespace {

// Low 64 bits of a * b in each 64-bit lane (AVX2 has no 64-bit multiply): the three 32 x 32 products that reach
// the low half.
__m256i mul64(__m256i a, std::uint64_t b) {
    const __m256i bLo = _mm256_set1_epi64x(static_cast<long long>(b & 0xFFFFFFFFu));
    const __m256i bHi = _mm256_set1_epi64x(static_cast<long long>(b >> 32));
    const __m256i cross = _mm256_add_epi64(_mm256_mul_epu32(_mm256_srli_epi64(a, 32), bLo), _mm256_mul_epu32(a, bHi));
    return _mm256_add_epi64(_mm256_mul_epu32(a, bLo), _mm256_slli_epi64(cross, 32));
}

// rng::splitmix64 on 4 lanes.
__m256i splitmix64(__m256i x) {
    x = _mm256_add_epi64(x, _mm256_set1_epi64x(static_cast<long long>(0x9E3779B97F4A7C15ull)));
    x = mul64(_mm256_xor_si256(x, _mm256_srli_epi64(x, 30)), 0xBF58476D1CE4E5B9ull);
    x = mul64(_mm256_xor_si256(x, _mm256_srli_epi64(x, 27)), 0x94D049BB133111EBull);
    return _mm256_xor_si256(x, _mm256_srli_epi64(x, 31));
}

// rng::uniform(-1, 1, ...) from the bits of 8 draws (two vectors of 4): top 24 bits, exactly converted, scaled by
// 2^-24, then lo + (hi - lo) * u, as the scalar function computes it.
__m256 uniformMinusOneToOne(__m256i bitsLo, __m256i bitsHi) {
    const __m256i pickLow32 = _mm256_setr_epi32(0, 2, 4, 6, 0, 2, 4, 6);
    const __m256i lo = _mm256_permutevar8x32_epi32(_mm256_srli_epi64(bitsLo, 40), pickLow32);
    const __m256i hi = _mm256_permutevar8x32_epi32(_mm256_srli_epi64(bitsHi, 40), pickLow32);
    const __m256 u = mul(_mm256_cvtepi32_ps(_mm256_permute2x128_si256(lo, hi, 0x20)), splat(1.0f / 16777216.0f));
    return add(splat(-1.0f), mul(splat(1.0f - (-1.0f)), u));
}

template <typename T>
void gather(const std::vector<T>& from, const std::uint32_t* order, std::size_t begin, std::size_t end,
            std::vector<T>& to) {
    for (std::size_t k = begin; k < end; ++k) to[k] = from[order[k]];
}

// Slots per update task: a multiple of 8 (whole blocks) and of 16 (a task's stores start on a 64-byte boundary
// of the arrays, give or take their allocation), large enough that claiming a task costs nothing.
constexpr std::size_t kUpdateChunk = 1024;

} // namespace

SimdSimulation::SimdSimulation(const ScenarioConfig& scenario, std::uint32_t threads)
    : count_(scenario.agentCount), side_(scenario.worldSide()), seed_(scenario.seed),
      seedHash_(rng::splitmix64(scenario.seed)) {
    cur_.resize(count_);
    sorted_.resize(count_);
    if (threads > 1) jobs_ = std::make_unique<JobSystem>(threads);
    scratch_.resize(threads);
    grid_.configure(side_, steer::kNeighborRadius);
    for (std::uint32_t id = 0; id < count_; ++id) {
        const steer::AgentState s = steer::spawn(side_, seed_, id);
        cur_.px[id] = s.position.x;
        cur_.py[id] = s.position.y;
        cur_.vx[id] = s.velocity.x;
        cur_.vy[id] = s.velocity.y;
        cur_.gx[id] = s.goal.x;
        cur_.gy[id] = s.goal.y;
        cur_.wx[id] = s.wander.x;
        cur_.wy[id] = s.wander.y;
        cur_.id[id] = id;
        cur_.cell[id] = packCell(s.position);
    }
}

std::uint32_t SimdSimulation::packCell(Vec2 p) const { return grid_.cellCoord(p.x) | grid_.cellCoord(p.y) << 16; }

void SimdSimulation::step() {
    const std::size_t n = count_;
    const std::span<const std::uint32_t> cells(cur_.cell.data(), n);
    if (!jobs_) {
        grid_.buildFromCells(cells);
        gatherRange(0, n);
        updateRange(0, n, scratch_[0]);
    } else {
        grid_.buildFromCellsParallel(cells, *jobs_, [&](std::size_t begin, std::size_t end) { gatherRange(begin, end); });
        const auto tasks = static_cast<std::uint32_t>((n + kUpdateChunk - 1) / kUpdateChunk);
        jobs_->run(tasks, [&](std::uint32_t task, std::uint32_t worker) {
            const std::size_t begin = task * kUpdateChunk;
            updateRange(begin, std::min(n, begin + kUpdateChunk), scratch_[worker]);
        });
    }
    for (Scratch& s : scratch_) {
        neighborTests_ += s.tested;
        s.tested = 0;
    }
    ++tick_;
}

void SimdSimulation::gatherRange(std::size_t begin, std::size_t end) {
    const std::uint32_t* order = grid_.items().data();
    gather(cur_.px, order, begin, end, sorted_.px);
    gather(cur_.py, order, begin, end, sorted_.py);
    gather(cur_.vx, order, begin, end, sorted_.vx);
    gather(cur_.vy, order, begin, end, sorted_.vy);
    gather(cur_.gx, order, begin, end, sorted_.gx);
    gather(cur_.gy, order, begin, end, sorted_.gy);
    gather(cur_.wx, order, begin, end, sorted_.wx);
    gather(cur_.wy, order, begin, end, sorted_.wy);
    gather(cur_.id, order, begin, end, sorted_.id);
    gather(cur_.cell, order, begin, end, sorted_.cell);
}

void SimdSimulation::updateRange(std::size_t begin, std::size_t end, Scratch& scratch) {
    // Update in cell order, 8 agents at a time: the sorted terms of each, then the 8 sums at once, then one
    // 8-wide integrate.
    std::uint64_t tested = 0;
    alignas(32) float sepX[8], sepY[8];
    const SeparationInput in = separationInput();
    std::size_t i = begin;
    for (; i + 8 <= end; i += 8) {
        separation8(in, i, 8, scratch, tested, sepX, sepY);
        integrate8(i, sepX, sepY);
    }
    for (; i < end; ++i) {
        alignas(32) float termX[8], termY[8];
        Vec2 sum{0.0f, 0.0f};
        if (sortedSeparationTerms(in, i, tested, termX, termY)) {
            for (std::size_t l = 0; l < 8; ++l) sum = sum + Vec2{termX[l], termY[l]};
        } else {
            sum = separationScalar(in, i, scratch);
        }
        integrate1(i, sum);
    }
    scratch.tested += tested;
}

void SimdSimulation::integrate8(std::size_t i, const float* sepXs, const float* sepYs) {
    using namespace steer;
    const SimdArrays& s = sorted_;

    // The two wander draws, as rng::bits computes them: splitmix64(seed), then the (agent, tick) word, then the
    // stream. The first two steps are the same for both draws, so they are done once.
    const __m256i tick = _mm256_set1_epi64x(tick_);
    const __m128i* ids = reinterpret_cast<const __m128i*>(&s.id[i]);
    const __m256i agentTickLo = _mm256_or_si256(_mm256_slli_epi64(_mm256_cvtepu32_epi64(_mm_loadu_si128(ids)), 32), tick);
    const __m256i agentTickHi = _mm256_or_si256(_mm256_slli_epi64(_mm256_cvtepu32_epi64(_mm_loadu_si128(ids + 1)), 32), tick);
    const __m256i seedHash = _mm256_set1_epi64x(static_cast<long long>(seedHash_));
    const __m256i hLo = splitmix64(_mm256_xor_si256(seedHash, agentTickLo));
    const __m256i hHi = splitmix64(_mm256_xor_si256(seedHash, agentTickHi));
    const __m256i streamX = _mm256_set1_epi64x(kWanderX), streamY = _mm256_set1_epi64x(kWanderY);
    const __m256 drawX = uniformMinusOneToOne(splitmix64(_mm256_xor_si256(hLo, streamX)),
                                              splitmix64(_mm256_xor_si256(hHi, streamX)));
    const __m256 drawY = uniformMinusOneToOne(splitmix64(_mm256_xor_si256(hLo, streamY)),
                                              splitmix64(_mm256_xor_si256(hHi, streamY)));

    const __m256 zero = _mm256_setzero_ps();
    const __m256 px = load(&s.px[i]), py = load(&s.py[i]);
    const __m256 vx = load(&s.vx[i]), vy = load(&s.vy[i]);
    const __m256 gx = load(&s.gx[i]), gy = load(&s.gy[i]);
    const __m256 wx = load(&s.wx[i]), wy = load(&s.wy[i]);

    // Arrive. Lanes at their goal (dist2 = 0) compute 0/0 and are then set to {0, 0}, as the scalar branch does.
    const __m256 toGoalX = sub(gx, px), toGoalY = sub(gy, py);
    const __m256 dist2 = lengthSquared(toGoalX, toGoalY);
    const __m256 dist = sqrt(dist2);
    const __m256 speed = select(less(dist, splat(kSlowRadius)), mul(splat(kMaxSpeed), div(dist, splat(kSlowRadius))),
                                splat(kMaxSpeed));
    const __m256 scale = div(speed, dist);
    const __m256 moving = greater(dist2, zero);
    const __m256 arriveX = sub(_mm256_and_ps(moving, mul(toGoalX, scale)), vx);
    const __m256 arriveY = sub(_mm256_and_ps(moving, mul(toGoalY, scale)), vy);

    // Wander.
    __m256 newWx = add(wx, mul(drawX, splat(kWanderJitter)));
    __m256 newWy = add(wy, mul(drawY, splat(kWanderJitter)));
    const __m256 w2 = lengthSquared(newWx, newWy);
    const __m256 wInv = div(splat(1.0f), sqrt(w2));
    const __m256 wOk = greater(w2, zero);
    newWx = select(wOk, mul(newWx, wInv), wx);
    newWy = select(wOk, mul(newWy, wInv), wy);

    // Force, velocity, position.
    __m256 fx = add(mul(arriveX, splat(kWeightArrive)), mul(load(sepXs), splat(kWeightSeparation)));
    __m256 fy = add(mul(arriveY, splat(kWeightArrive)), mul(load(sepYs), splat(kWeightSeparation)));
    fx = add(fx, mul(newWx, splat(kWeightWander)));
    fy = add(fy, mul(newWy, splat(kWeightWander)));
    truncate(fx, fy, kMaxForce);
    __m256 nvx = add(vx, mul(fx, splat(kDt)));
    __m256 nvy = add(vy, mul(fy, splat(kDt)));
    truncate(nvx, nvy, kMaxSpeed);
    __m256 npx = add(px, mul(nvx, splat(kDt)));
    __m256 npy = add(py, mul(nvy, splat(kDt)));

    // Walls: clamp the position, zero the velocity component (+0.0f, as the scalar code writes).
    const __m256 side = splat(side_);
    const __m256 outX = _mm256_or_ps(less(npx, zero), greater(npx, side));
    const __m256 outY = _mm256_or_ps(less(npy, zero), greater(npy, side));
    npx = select(outX, _mm256_min_ps(_mm256_max_ps(npx, zero), side), npx);
    npy = select(outY, _mm256_min_ps(_mm256_max_ps(npy, zero), side), npy);
    nvx = _mm256_andnot_ps(outX, nvx);
    nvy = _mm256_andnot_ps(outY, nvy);

    store(&cur_.px[i], npx);
    store(&cur_.py[i], npy);
    store(&cur_.vx[i], nvx);
    store(&cur_.vy[i], nvy);
    store(&cur_.wx[i], newWx);
    store(&cur_.wy[i], newWy);
    store(&cur_.gx[i], gx);
    store(&cur_.gy[i], gy);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(&cur_.id[i]),
                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(&s.id[i])));

    // Cell of the new position, as UniformGrid::cellCoord: truncate p / cellSize, clamp to the grid. Positions
    // are inside [0, side] after the walls, so the quotient fits an int32.
    const __m256 invCell = splat(grid_.invCellSize());
    const __m256i lastCell = _mm256_set1_epi32(static_cast<int>(grid_.dim() - 1));
    const __m256i noCell = _mm256_setzero_si256();
    const __m256i cx = _mm256_min_epi32(_mm256_max_epi32(_mm256_cvttps_epi32(mul(npx, invCell)), noCell), lastCell);
    const __m256i cy = _mm256_min_epi32(_mm256_max_epi32(_mm256_cvttps_epi32(mul(npy, invCell)), noCell), lastCell);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(&cur_.cell[i]), _mm256_or_si256(cx, _mm256_slli_epi32(cy, 16)));

    // Goal reached: a new goal, drawn by the scalar rejection loop (a few agents per tick).
    const __m256 reached = less(lengthSquared(sub(gx, npx), sub(gy, npy)),
                                splat(kGoalReachedRadius * kGoalReachedRadius));
    for (unsigned m = static_cast<unsigned>(_mm256_movemask_ps(reached)); m != 0; m &= m - 1) {
        const std::size_t slot = i + static_cast<std::size_t>(_tzcnt_u32(m));
        const Vec2 g = newGoal({cur_.px[slot], cur_.py[slot]}, side_, seed_, s.id[slot], tick_ + 1);
        cur_.gx[slot] = g.x;
        cur_.gy[slot] = g.y;
    }
}

void SimdSimulation::integrate1(std::size_t i, Vec2 separation) {
    const SimdArrays& s = sorted_;
    const steer::AgentState state{{s.px[i], s.py[i]}, {s.vx[i], s.vy[i]}, {s.gx[i], s.gy[i]}, {s.wx[i], s.wy[i]}};
    const steer::AgentState next = steer::integrate(state, separation, side_, seed_, s.id[i], tick_);
    cur_.px[i] = next.position.x;
    cur_.py[i] = next.position.y;
    cur_.vx[i] = next.velocity.x;
    cur_.vy[i] = next.velocity.y;
    cur_.gx[i] = next.goal.x;
    cur_.gy[i] = next.goal.y;
    cur_.wx[i] = next.wander.x;
    cur_.wy[i] = next.wander.y;
    cur_.id[i] = s.id[i];
    cur_.cell[i] = packCell(next.position);
}

void SimdSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(count_);
    for (std::size_t i = 0; i < count_; ++i) {
        out[cur_.id[i]] = {cur_.id[i], {cur_.px[i], cur_.py[i]}, {cur_.vx[i], cur_.vy[i]}};
    }
}

} // namespace throng
