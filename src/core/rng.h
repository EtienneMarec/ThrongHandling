#pragma once

#include <cstdint>

// Counter-based random numbers.
//
// There is no generator state: a number is a pure function of (seed, agent id, tick, stream).
// So the result never depends on the order in which agents are updated, on how they are sorted
// in memory, or on how many threads run. `stream` names what the number is used for (spawn x,
// wander angle, ...), so that adding a new draw never shifts the existing ones.

namespace throng::rng {

// SplitMix64 finalizer (Steele, Lea, Flood, "Fast Splittable Pseudorandom Number Generators", 2014).
// With x = 0 it returns 0xE220A8397B1DCDAF, the first output of SplitMix64 seeded with 0.
constexpr std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

constexpr std::uint64_t bits(std::uint64_t seed, std::uint32_t agent, std::uint32_t tick, std::uint32_t stream) {
    std::uint64_t h = splitmix64(seed);
    h = splitmix64(h ^ ((static_cast<std::uint64_t>(agent) << 32) | tick));
    h = splitmix64(h ^ stream);
    return h;
}

// Uniform float in [0, 1). Uses the top 24 bits, which a float represents exactly.
constexpr float uniform01(std::uint64_t seed, std::uint32_t agent, std::uint32_t tick, std::uint32_t stream) {
    return static_cast<float>(bits(seed, agent, tick, stream) >> 40) * (1.0f / 16777216.0f);
}

// Uniform float in [lo, hi).
constexpr float uniform(float lo, float hi, std::uint64_t seed, std::uint32_t agent, std::uint32_t tick,
                        std::uint32_t stream) {
    return lo + (hi - lo) * uniform01(seed, agent, tick, stream);
}

} // namespace throng::rng
