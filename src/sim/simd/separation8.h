#pragma once

#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"
#include "sim/simd/avx2.h"

#include <cstddef>
#include <vector>

// The separation sum of steer::separationTerm in ascending id order, for agents stored in cell order, 8 at a time.
// Same bits as the naive sum. Ids must stay below 2^29.

namespace throng {

// Agents in the cell order of `grid`; every array has 8 readable slots past the last agent.
struct SeparationInput {
    const float* px;
    const float* py;
    const std::uint32_t* id;
    const std::uint32_t* cell; // cx | cy << 16
    const UniformGrid* grid;
};

// Per-thread memory: the scalar path's terms (grown when an agent has more terms than ever before) and the
// neighbor test count. One cache line apart, so threads never write the same line.
struct alignas(64) SeparationScratch {
    std::vector<std::uint32_t> termId;
    std::vector<float> termX, termY;
    std::uint64_t tested = 0;
};

// Separation terms of agent i in ascending id order, written to termX/termY (8 floats each, 32-byte aligned), +0.0f
// past the last term. Adds the candidates tested to `tested`. Returns false, writing nothing, if the agent has more
// than 8 terms.
inline bool sortedSeparationTerms(const SeparationInput& in, std::size_t i, std::uint64_t& tested, float* termX, float* termY) {
    using namespace avx2;
    const float* px = in.px;
    const float* py = in.py;
    const std::uint32_t* ids = in.id;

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
    const std::uint32_t cell = in.cell[i];
    const std::uint32_t rows = in.grid->nearbyRows(cell & 0xFFFFu, cell >> 16, rowBegin, rowEnd);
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

// Same sum, scalar, for an agent with more than 8 terms (dense crowds only).
inline Vec2 separationScalar(const SeparationInput& in, std::size_t i, SeparationScratch& scratch) {
    const float* px = in.px;
    const float* py = in.py;
    const std::uint32_t* ids = in.id;
    const Vec2 self{px[i], py[i]};
    std::size_t candidates = 0;
    in.grid->forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) { candidates += end - begin; });
    if (scratch.termId.size() < candidates) {
        scratch.termId.resize(candidates);
        scratch.termX.resize(candidates);
        scratch.termY.resize(candidates);
    }
    std::uint32_t* outId = scratch.termId.data();
    float* outX = scratch.termX.data();
    float* outY = scratch.termY.data();
    std::uint32_t k = 0;
    in.grid->forEachNearbyRow(self, [&](std::uint32_t begin, std::uint32_t end) {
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

// Separation sums of agents [i, i + lanes), lanes <= 8, written to sepX/sepY (8 floats, 32-byte aligned); +0.0f in the
// other lanes.
inline void separation8(const SeparationInput& in, std::size_t i, std::size_t lanes, SeparationScratch& scratch,
                        std::uint64_t& tested, float* sepX, float* sepY) {
    alignas(32) float tileX[8][8], tileY[8][8];
    for (std::size_t lane = 0; lane < 8; ++lane) {
        if (lane < lanes && sortedSeparationTerms(in, i + lane, tested, tileX[lane], tileY[lane])) continue;
        // More than 8 terms: the scalar sum, as the row {sum, 0, ..., 0}, which sums to the same bits.
        const Vec2 s = lane < lanes ? separationScalar(in, i + lane, scratch) : Vec2{0.0f, 0.0f};
        for (std::size_t l = 0; l < 8; ++l) tileX[lane][l] = tileY[lane][l] = 0.0f;
        tileX[lane][0] = s.x;
        tileY[lane][0] = s.y;
    }
    avx2::sumRowsInOrder(tileX, sepX);
    avx2::sumRowsInOrder(tileY, sepY);
}

} // namespace throng
