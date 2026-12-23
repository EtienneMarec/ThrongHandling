#include "sim/nav/crowd_map.h"

#include <algorithm>

namespace throng::nav {

namespace {

// Bit k of kAgainst[c]: direction k goes against direction c (more than 90 degrees apart). Codes: E, W, N, S, NE, NW, SE, SW.
constexpr std::uint8_t bits(int a, int b, int c) { return static_cast<std::uint8_t>(1 << a | 1 << b | 1 << c); }
constexpr std::uint8_t kAgainst[8] = {bits(1, 5, 7), bits(0, 4, 6), bits(3, 6, 7), bits(2, 4, 5),
                                      bits(7, 1, 3), bits(6, 0, 3), bits(5, 1, 2), bits(4, 0, 2)};

} // namespace

CrowdMap::CrowdMap(const NavGrid& grid) : count_(grid.blocked.size() * 8, 0), level_(grid.blocked.size() * 8, 0) {}

void CrowdMap::updateCells(std::size_t begin, std::size_t end) {
    if (samples_ == 0) return;
    const std::uint32_t scale = kOne * 256 / std::min(samples_, kOne * 256); // of one agent seen in every sample, * 256
    for (std::size_t i = begin * 8; i < end * 8; ++i) {
        const std::uint32_t now = std::min(count_[i] * scale >> 8, 0xFFFFu);
        level_[i] = static_cast<std::uint16_t>((level_[i] + now) / 2);
        count_[i] = 0;
    }
}

std::uint32_t CrowdMap::cost(std::uint32_t cell, std::uint8_t code) const {
    const std::uint16_t* level = &level_[static_cast<std::size_t>(cell) * 8];
    std::uint32_t all = 0, against = 0;
    for (std::uint32_t k = 0; k < 8; ++k) {
        all += level[k];
        if (kAgainst[code] >> k & 1u) against += level[k];
    }
    return (all * kAgentCost + against * kAgainstCost) / kOne;
}

void CrowdMap::save(ByteWriter& w) const {
    w.sparse(count_);
    w.sparse(level_);
    w.put(samples_);
}

void CrowdMap::load(ByteReader& r) {
    r.sparse(count_);
    r.sparse(level_);
    samples_ = r.get<std::uint32_t>();
}

} // namespace throng::nav
