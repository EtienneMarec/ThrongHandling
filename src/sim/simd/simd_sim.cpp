#include "sim/simd/simd_sim.h"

#include <immintrin.h>

#if !defined(__AVX2__)
#error "the simd version needs AVX2 (see cmake/ThrongCompilerFlags.cmake)"
#endif

#include <algorithm>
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

// out[a] = 0 + rows[a][0] + rows[a][1] + ... + rows[a][7], added in that order, for the 8 rows at once: an 8x8
// transpose, then 8 vector adds. This is sumInIdOrder on each row: the rows hold the terms in id order, then
// +0.0f lanes, which leave the sum unchanged (it starts at +0.0f, and a round-to-nearest sum is -0.0f only when
// both operands are, so it is never -0.0f, and s + 0 = s).
void sumRowsInOrder(const float (*rows)[8], float* out) {
    const __m256 t0 = _mm256_unpacklo_ps(load(rows[0]), load(rows[1]));
    const __m256 t1 = _mm256_unpackhi_ps(load(rows[0]), load(rows[1]));
    const __m256 t2 = _mm256_unpacklo_ps(load(rows[2]), load(rows[3]));
    const __m256 t3 = _mm256_unpackhi_ps(load(rows[2]), load(rows[3]));
    const __m256 t4 = _mm256_unpacklo_ps(load(rows[4]), load(rows[5]));
    const __m256 t5 = _mm256_unpackhi_ps(load(rows[4]), load(rows[5]));
    const __m256 t6 = _mm256_unpacklo_ps(load(rows[6]), load(rows[7]));
    const __m256 t7 = _mm256_unpackhi_ps(load(rows[6]), load(rows[7]));
    const __m256 u0 = _mm256_shuffle_ps(t0, t2, 0x44);
    const __m256 u1 = _mm256_shuffle_ps(t0, t2, 0xEE);
    const __m256 u2 = _mm256_shuffle_ps(t1, t3, 0x44);
    const __m256 u3 = _mm256_shuffle_ps(t1, t3, 0xEE);
    const __m256 u4 = _mm256_shuffle_ps(t4, t6, 0x44);
    const __m256 u5 = _mm256_shuffle_ps(t4, t6, 0xEE);
    const __m256 u6 = _mm256_shuffle_ps(t5, t7, 0x44);
    const __m256 u7 = _mm256_shuffle_ps(t5, t7, 0xEE);
    // Column l holds element l of every row.
    __m256 sum = _mm256_setzero_ps();
    sum = add(sum, _mm256_permute2f128_ps(u0, u4, 0x20));
    sum = add(sum, _mm256_permute2f128_ps(u1, u5, 0x20));
    sum = add(sum, _mm256_permute2f128_ps(u2, u6, 0x20));
    sum = add(sum, _mm256_permute2f128_ps(u3, u7, 0x20));
    sum = add(sum, _mm256_permute2f128_ps(u0, u4, 0x31));
    sum = add(sum, _mm256_permute2f128_ps(u1, u5, 0x31));
    sum = add(sum, _mm256_permute2f128_ps(u2, u6, 0x31));
    sum = add(sum, _mm256_permute2f128_ps(u3, u7, 0x31));
    store(out, sum);
}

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
    alignas(32) float tileX[8][8], tileY[8][8];
    alignas(32) float sepX[8], sepY[8];
    std::size_t i = begin;
    for (; i + 8 <= end; i += 8) {
        for (std::size_t lane = 0; lane < 8; ++lane) {
            if (!sortedTerms(i + lane, tested, tileX[lane], tileY[lane])) {
                // More than 8 terms: the scalar sum, as the row {sum, 0, ..., 0}, which sums to the same bits.
                const Vec2 s = separationScalar(i + lane, scratch);
                for (std::size_t l = 0; l < 8; ++l) tileX[lane][l] = tileY[lane][l] = 0.0f;
                tileX[lane][0] = s.x;
                tileY[lane][0] = s.y;
            }
        }
        sumRowsInOrder(tileX, sepX);
        sumRowsInOrder(tileY, sepY);
        integrate8(i, sepX, sepY);
    }
    for (; i < end; ++i) {
        alignas(32) float termX[8], termY[8];
        Vec2 sum{0.0f, 0.0f};
        if (sortedTerms(i, tested, termX, termY)) {
            for (std::size_t l = 0; l < 8; ++l) sum = sum + Vec2{termX[l], termY[l]};
        } else {
            sum = separationScalar(i, scratch);
        }
        integrate1(i, sum);
    }
    scratch.tested += tested;
}

bool SimdSimulation::sortedTerms(std::size_t i, std::uint64_t& tested, float* termX, float* termY) {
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
    const std::uint32_t cell = sorted_.cell[i];
    const std::uint32_t rows = grid_.nearbyRows(cell & 0xFFFFu, cell >> 16, rowBegin, rowEnd);
    for (std::uint32_t r = 0; r < rows; ++r) {
        tested += rowEnd[r] - rowBegin[r];
        testEight(rowBegin[r], rowEnd[r]);
        for (std::uint32_t j = rowBegin[r] + 8; j < rowEnd[r]; j += 8) testEight(j, rowEnd[r]);
    }
    if (k > 8) return false;

    // Ascending id order: sort the keys (id << 3 | lane) with a fixed network, then move the terms by their lane.
    // Lanes past k get the largest key, so they end up past k, and their terms are set to +0.0f.
    const __m256i valid = _mm256_cmpgt_epi32(_mm256_set1_epi32(static_cast<int>(k)), laneIndex);
    __m256i key = _mm256_or_si256(_mm256_slli_epi32(accId, 3), laneIndex);
    key = _mm256_or_si256(key, _mm256_andnot_si256(valid, _mm256_set1_epi32(-1)));
    const __m256i from = _mm256_and_si256(sortNetwork8(key), seven);
    _mm256_store_ps(termX, _mm256_and_ps(_mm256_permutevar8x32_ps(accX, from), _mm256_castsi256_ps(valid)));
    _mm256_store_ps(termY, _mm256_and_ps(_mm256_permutevar8x32_ps(accY, from), _mm256_castsi256_ps(valid)));
    return true;
}

Vec2 SimdSimulation::separationScalar(std::size_t i, Scratch& scratch) {
    const float* px = sorted_.px.data();
    const float* py = sorted_.py.data();
    const std::uint32_t* ids = sorted_.id.data();
    const Vec2 self{px[i], py[i]};
    std::size_t candidates = 0;
    grid_.forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) { candidates += end - begin; });
    if (scratch.termId.size() < candidates) {
        scratch.termId.resize(candidates);
        scratch.termX.resize(candidates);
        scratch.termY.resize(candidates);
    }
    std::uint32_t* outId = scratch.termId.data();
    float* outX = scratch.termX.data();
    float* outY = scratch.termY.data();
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
