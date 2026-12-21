#include "sim/simd/simd_sim.h"

#include <immintrin.h>

#if !defined(__AVX2__)
#error "the simd version needs AVX2 (see cmake/ThrongCompilerFlags.cmake)"
#endif

#include <array>
#include <span>

namespace throng {

namespace {

// kCompress[m] lists the lanes set in the 8-bit mask m, in ascending order, then zeros. Permuting a vector by
// it packs the selected lanes to the front, in their original order.
constexpr std::array<std::array<std::uint8_t, 8>, 256> makeCompressTable() {
    std::array<std::array<std::uint8_t, 8>, 256> table{};
    for (int m = 0; m < 256; ++m) {
        int k = 0;
        for (int lane = 0; lane < 8; ++lane) {
            if (m & (1 << lane)) table[m][k++] = static_cast<std::uint8_t>(lane);
        }
    }
    return table;
}
alignas(64) constexpr std::array<std::array<std::uint8_t, 8>, 256> kCompress = makeCompressTable();

__m256i compressIndices(unsigned mask) {
    return _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(kCompress[mask].data())));
}

// Short names for the 8-wide float operations. Each one is a single correctly rounded IEEE operation, like its
// scalar counterpart in steer::integrate; none of them fuses a multiply and an add.
__m256 load(const float* p) { return _mm256_loadu_ps(p); }
void store(float* p, __m256 v) { _mm256_storeu_ps(p, v); }
__m256 splat(float v) { return _mm256_set1_ps(v); }
__m256 add(__m256 a, __m256 b) { return _mm256_add_ps(a, b); }
__m256 sub(__m256 a, __m256 b) { return _mm256_sub_ps(a, b); }
__m256 mul(__m256 a, __m256 b) { return _mm256_mul_ps(a, b); }
__m256 div(__m256 a, __m256 b) { return _mm256_div_ps(a, b); }
__m256 sqrt(__m256 a) { return _mm256_sqrt_ps(a); }
__m256 lengthSquared(__m256 x, __m256 y) { return add(mul(x, x), mul(y, y)); }
__m256 less(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_LT_OQ); }
__m256 greater(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_GT_OQ); }
// mask ? a : b, lane by lane.
__m256 select(__m256 mask, __m256 a, __m256 b) { return _mm256_blendv_ps(b, a, mask); }

// steer::truncate on 8 vectors.
void truncate(__m256& x, __m256& y, float maxLength) {
    const __m256 len2 = lengthSquared(x, y);
    const __m256 over = greater(len2, splat(maxLength * maxLength));
    const __m256 k = div(splat(maxLength), sqrt(len2));
    x = select(over, mul(x, k), x);
    y = select(over, mul(y, k), y);
}

// One layer of a sorting network on 8 unsigned keys: each lane meets the lane `partner` names (itself if idle) and
// keeps the min, or the max for the lanes set in Hi.
template <int Hi>
__m256i compareExchange(__m256i v, __m256i partner) {
    const __m256i p = _mm256_permutevar8x32_epi32(v, partner);
    return _mm256_blend_epi32(_mm256_min_epu32(v, p), _mm256_max_epu32(v, p), Hi);
}

// Sorts 8 unsigned keys, ascending. Batcher's 19-comparator network in 6 layers (Knuth, TAOCP vol. 3, 5.3.4),
// checked on every 0-1 input.
__m256i sortNetwork8(__m256i v) {
    v = compareExchange<0xCC>(v, _mm256_setr_epi32(2, 3, 0, 1, 6, 7, 4, 5));
    v = compareExchange<0xF0>(v, _mm256_setr_epi32(4, 5, 6, 7, 0, 1, 2, 3));
    v = compareExchange<0xAA>(v, _mm256_setr_epi32(1, 0, 3, 2, 5, 4, 7, 6));
    v = compareExchange<0x30>(v, _mm256_setr_epi32(0, 1, 4, 5, 2, 3, 6, 7));
    v = compareExchange<0x50>(v, _mm256_setr_epi32(0, 4, 2, 6, 1, 5, 3, 7));
    v = compareExchange<0x54>(v, _mm256_setr_epi32(0, 2, 1, 4, 3, 6, 5, 7));
    return v;
}

void gather(const std::vector<float>& from, std::span<const std::uint32_t> order, std::vector<float>& to) {
    for (std::size_t k = 0; k < order.size(); ++k) to[k] = from[order[k]];
}

void gather(const std::vector<std::uint32_t>& from, std::span<const std::uint32_t> order,
            std::vector<std::uint32_t>& to) {
    for (std::size_t k = 0; k < order.size(); ++k) to[k] = from[order[k]];
}

} // namespace

SimdSimulation::SimdSimulation(const ScenarioConfig& scenario)
    : count_(scenario.agentCount), side_(scenario.worldSide()), seed_(scenario.seed) {
    cur_.resize(count_);
    sorted_.resize(count_);
    termId_.assign(count_ + SimdArrays::kPad, 0);
    termX_.assign(count_ + SimdArrays::kPad, 0.0f);
    termY_.assign(count_ + SimdArrays::kPad, 0.0f);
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
    }
}

void SimdSimulation::step() {
    const std::size_t n = count_;
    grid_.build(std::span<const float>(cur_.px.data(), n), std::span<const float>(cur_.py.data(), n), side_,
                steer::kNeighborRadius);
    const std::span<const std::uint32_t> order = grid_.items();
    gather(cur_.px, order, sorted_.px);
    gather(cur_.py, order, sorted_.py);
    gather(cur_.vx, order, sorted_.vx);
    gather(cur_.vy, order, sorted_.vy);
    gather(cur_.gx, order, sorted_.gx);
    gather(cur_.gy, order, sorted_.gy);
    gather(cur_.wx, order, sorted_.wx);
    gather(cur_.wy, order, sorted_.wy);
    gather(cur_.id, order, sorted_.id);

    // Update in cell order, 8 agents at a time: their separation sums one by one, then one 8-wide integrate.
    std::uint64_t tested = 0;
    alignas(32) float sepX[8], sepY[8];
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        for (std::size_t lane = 0; lane < 8; ++lane) {
            const Vec2 s = separation(i + lane, tested);
            sepX[lane] = s.x;
            sepY[lane] = s.y;
        }
        integrate8(i, sepX, sepY);
    }
    for (; i < n; ++i) integrate1(i, separation(i, tested));
    neighborTests_ += tested;
    ++tick_;
}

Vec2 SimdSimulation::separation(std::size_t i, std::uint64_t& tested) {
    const float* px = sorted_.px.data();
    const float* py = sorted_.py.data();
    const std::uint32_t* ids = sorted_.id.data();

    const __m256 sx = splat(px[i]);
    const __m256 sy = splat(py[i]);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 radius2 = splat(steer::kNeighborRadius2);
    const __m256 one = splat(1.0f);
    const __m256i laneIndex = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
    const __m256i seven = _mm256_set1_epi32(7);

    // Same test and term as steer::separationTerm, on 8 candidates at once. Every lane computes its term; the
    // lanes in range (and inside the row) are appended to the agent's terms, kept in registers: lane l of the
    // accumulators holds term number l. No branch on the data.
    __m256 accX = zero, accY = zero;
    __m256i accId = _mm256_setzero_si256();
    std::uint32_t k = 0; // terms so far; more than 8 sends the agent to the scalar path
    auto testEight = [&](std::uint32_t j, std::uint32_t end) {
        const __m256 dx = sub(sx, load(px + j));
        const __m256 dy = sub(sy, load(py + j));
        const __m256 d2 = lengthSquared(dx, dy);
        const __m256 inRow =
            _mm256_castsi256_ps(_mm256_cmpgt_epi32(_mm256_set1_epi32(static_cast<int>(end - j)), laneIndex));
        const __m256 keep = _mm256_and_ps(_mm256_and_ps(greater(d2, zero), less(d2, radius2)), inRow);
        const unsigned mask = static_cast<unsigned>(_mm256_movemask_ps(keep));
        const auto count = static_cast<std::uint32_t>(_mm_popcnt_u32(mask));
        const __m256 inv = div(one, d2);

        // Lane l of the accumulators takes kept candidate number l - k: the packing permutation, shifted by k.
        const __m256i kv = _mm256_set1_epi32(static_cast<int>(k));
        const __m256i from = _mm256_permutevar8x32_epi32(compressIndices(mask),
                                                         _mm256_and_si256(_mm256_sub_epi32(laneIndex, kv), seven));
        const __m256i placeI =
            _mm256_andnot_si256(_mm256_cmpgt_epi32(kv, laneIndex),
                                _mm256_cmpgt_epi32(_mm256_set1_epi32(static_cast<int>(k + count)), laneIndex));
        const __m256 place = _mm256_castsi256_ps(placeI);
        accX = select(place, _mm256_permutevar8x32_ps(mul(dx, inv), from), accX);
        accY = select(place, _mm256_permutevar8x32_ps(mul(dy, inv), from), accY);
        const __m256i id8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ids + j));
        accId = _mm256_blendv_epi8(accId, _mm256_permutevar8x32_epi32(id8, from), placeI);
        k += count;
    };
    // One pass of 8 per row whatever its length (an empty row keeps no lane); longer rows, rare at the reference
    // density, loop.
    std::uint32_t rowBegin[3], rowEnd[3];
    const std::uint32_t rows = grid_.nearbyRows({px[i], py[i]}, rowBegin, rowEnd);
    for (std::uint32_t r = 0; r < rows; ++r) {
        tested += rowEnd[r] - rowBegin[r];
        testEight(rowBegin[r], rowEnd[r]);
        for (std::uint32_t j = rowBegin[r] + 8; j < rowEnd[r]; j += 8) testEight(j, rowEnd[r]);
    }
    if (k > 8) return separationScalar(i);

    // Ascending id order: sort the keys (id << 3 | lane) with a fixed network, then move the terms by their lane.
    // Lanes past k get the largest key, so they end up past k, and their terms are set to +0.0f.
    const __m256i valid = _mm256_cmpgt_epi32(_mm256_set1_epi32(static_cast<int>(k)), laneIndex);
    __m256i key = _mm256_or_si256(_mm256_slli_epi32(accId, 3), laneIndex);
    key = _mm256_or_si256(key, _mm256_andnot_si256(valid, _mm256_set1_epi32(-1)));
    const __m256i from = _mm256_and_si256(sortNetwork8(key), seven);
    alignas(32) float termX[8], termY[8];
    _mm256_store_ps(termX, _mm256_and_ps(_mm256_permutevar8x32_ps(accX, from), _mm256_castsi256_ps(valid)));
    _mm256_store_ps(termY, _mm256_and_ps(_mm256_permutevar8x32_ps(accY, from), _mm256_castsi256_ps(valid)));

    // The sum in that order, as sumInIdOrder. The +0.0f lanes past k leave it unchanged: it starts at +0.0f and
    // a round-to-nearest sum is -0.0f only when both operands are, so it is never -0.0f, and s + 0 = s.
    Vec2 sum{0.0f, 0.0f};
    for (std::size_t lane = 0; lane < 8; ++lane) sum = sum + Vec2{termX[lane], termY[lane]};
    return sum;
}

Vec2 SimdSimulation::separationScalar(std::size_t i) {
    const float* px = sorted_.px.data();
    const float* py = sorted_.py.data();
    const std::uint32_t* ids = sorted_.id.data();
    std::uint32_t* outId = termId_.data();
    float* outX = termX_.data();
    float* outY = termY_.data();
    const Vec2 self{px[i], py[i]};
    std::uint32_t k = 0;
    grid_.forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) {
        for (std::uint32_t j = begin; j < end; ++j) {
            Vec2 term;
            if (steer::separationTerm(self, {px[j], py[j]}, term)) {
                outId[k] = ids[j];
                outX[k] = term.x;
                outY[k] = term.y;
                ++k;
            }
        }
    });
    // Ascending id order, then the sum, exactly as sumInIdOrder.
    for (std::uint32_t a = 1; a < k; ++a) {
        const std::uint32_t key = outId[a];
        const float keyX = outX[a], keyY = outY[a];
        std::uint32_t b = a;
        for (; b > 0 && outId[b - 1] > key; --b) {
            outId[b] = outId[b - 1];
            outX[b] = outX[b - 1];
            outY[b] = outY[b - 1];
        }
        outId[b] = key;
        outX[b] = keyX;
        outY[b] = keyY;
    }
    Vec2 sum{0.0f, 0.0f};
    for (std::uint32_t a = 0; a < k; ++a) sum = sum + Vec2{outX[a], outY[a]};
    return sum;
}

void SimdSimulation::integrate8(std::size_t i, const float* sepXs, const float* sepYs) {
    using namespace steer;
    const SimdArrays& s = sorted_;

    // The two wander draws stay scalar (64-bit multiplies), with the same calls as steer::integrate.
    alignas(32) float drawX[8], drawY[8];
    for (std::size_t lane = 0; lane < 8; ++lane) {
        const std::uint32_t id = s.id[i + lane];
        drawX[lane] = rng::uniform(-1.0f, 1.0f, seed_, id, tick_, kWanderX);
        drawY[lane] = rng::uniform(-1.0f, 1.0f, seed_, id, tick_, kWanderY);
    }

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
    __m256 newWx = add(wx, mul(load(drawX), splat(kWanderJitter)));
    __m256 newWy = add(wy, mul(load(drawY), splat(kWanderJitter)));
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
}

void SimdSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(count_);
    for (std::size_t i = 0; i < count_; ++i) {
        out[cur_.id[i]] = {cur_.id[i], {cur_.px[i], cur_.py[i]}, {cur_.vx[i], cur_.vy[i]}};
    }
}

} // namespace throng
