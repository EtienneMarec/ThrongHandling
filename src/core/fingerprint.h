#pragma once

#include "core/vec2.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// State fingerprint.
//
// Every simulation version exports its state as a list of canonical AgentSnapshot records,
// sorted by agent id. The fingerprint hashes the raw bits of every field in that order, so two
// versions match only if every float is bit-identical (0.0f and -0.0f differ on purpose).
// AgentSnapshot grows when a layer adds state (goal, path, ...).

namespace throng {

struct AgentSnapshot {
    std::uint32_t id = 0;
    Vec2 position;
    Vec2 velocity;
};

// FNV-1a, 64 bits. Bytes are fed in little-endian order whatever the platform.
class Fnv1a64 {
public:
    static constexpr std::uint64_t kOffsetBasis = 14695981039346656037ull;
    static constexpr std::uint64_t kPrime = 1099511628211ull;

    constexpr void byte(std::uint8_t b) {
        hash_ ^= b;
        hash_ *= kPrime;
    }
    constexpr void bytes(std::string_view s) {
        for (char c : s) byte(static_cast<std::uint8_t>(c));
    }
    constexpr void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) byte(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    constexpr void f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
    constexpr std::uint64_t value() const { return hash_; }

private:
    std::uint64_t hash_ = kOffsetBasis;
};

// Requires `agents` sorted by strictly increasing id (checked, throws std::invalid_argument).
std::uint64_t fingerprint(std::span<const AgentSnapshot> agents);

// First place where two snapshots differ, to find where two versions diverge.
struct Divergence {
    bool found = false;
    std::size_t index = 0;        // position in the snapshot lists
    std::uint32_t agentId = 0;    // id in the first list
    std::string_view field;       // "count", "id", "position.x", ...
    float valueA = 0.0f;
    float valueB = 0.0f;
};

Divergence firstDifference(std::span<const AgentSnapshot> a, std::span<const AgentSnapshot> b);

} // namespace throng
