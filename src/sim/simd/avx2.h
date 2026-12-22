#pragma once

#include <immintrin.h>

#if !defined(__AVX2__)
#error "the simd versions need AVX2 (see cmake/ThrongCompilerFlags.cmake)"
#endif

#include <array>
#include <bit>
#include <cstdint>

// 8-wide building blocks shared by the simd versions (sim/simd, sim/city/city_simd).

namespace throng::avx2 {

// Bit counts of a lane mask; the lowest set bit of a mask that is not 0.
#ifdef __EMSCRIPTEN__ // has the AVX2 headers, not these two instructions
inline std::uint32_t countBits(unsigned mask) { return static_cast<std::uint32_t>(std::popcount(mask)); }
inline std::uint32_t lowestBit(unsigned mask) { return static_cast<std::uint32_t>(std::countr_zero(mask)); }
#else
inline std::uint32_t countBits(unsigned mask) { return static_cast<std::uint32_t>(_mm_popcnt_u32(mask)); }
inline std::uint32_t lowestBit(unsigned mask) { return _tzcnt_u32(mask); }
#endif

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
alignas(64) inline constexpr std::array<std::array<std::uint8_t, 8>, 256> kCompress = makeCompressTable();

inline __m256i compressIndices(unsigned mask) {
    return _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(kCompress[mask].data())));
}

// Short names for the 8-wide float operations. Each one is a single correctly rounded IEEE operation, like its
// scalar counterpart in steer::integrate; none of them fuses a multiply and an add.
inline __m256 load(const float* p) { return _mm256_loadu_ps(p); }
inline void store(float* p, __m256 v) { _mm256_storeu_ps(p, v); }
inline __m256 splat(float v) { return _mm256_set1_ps(v); }
inline __m256 add(__m256 a, __m256 b) { return _mm256_add_ps(a, b); }
inline __m256 sub(__m256 a, __m256 b) { return _mm256_sub_ps(a, b); }
inline __m256 mul(__m256 a, __m256 b) { return _mm256_mul_ps(a, b); }
inline __m256 div(__m256 a, __m256 b) { return _mm256_div_ps(a, b); }
inline __m256 sqrt(__m256 a) { return _mm256_sqrt_ps(a); }
inline __m256 lengthSquared(__m256 x, __m256 y) { return add(mul(x, x), mul(y, y)); }
inline __m256 less(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_LT_OQ); }
inline __m256 greater(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_GT_OQ); }
// mask ? a : b, lane by lane.
inline __m256 select(__m256 mask, __m256 a, __m256 b) { return _mm256_blendv_ps(b, a, mask); }

// steer::truncate on 8 vectors.
inline void truncate(__m256& x, __m256& y, float maxLength) {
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
inline __m256i sortNetwork8(__m256i v) {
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
inline void sumRowsInOrder(const float (*rows)[8], float* out) {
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

} // namespace throng::avx2
