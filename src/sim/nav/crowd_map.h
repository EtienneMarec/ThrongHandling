#pragma once

#include "core/bytes.h"
#include "sim/nav/nav_grid.h"

#include <atomic>
#include <cstdint>
#include <vector>

// How many agents stand in each cell and which way they walk, averaged over time, turned into an extra cost for the flow
// fields: routes spread over the free ground, and the two directions of a street part into lanes.
//
// Integer counts, so the result does not depend on the order in which agents are added.

namespace throng::nav {

class CrowdMap {
public:
    // Extra cost of entering a cell, per agent standing in it (a straight step costs kStraightCost): for any agent, and
    // on top of it for one that walks against the step. Chosen on other seeds than the results (docs/journal.md).
    static constexpr std::uint32_t kAgentCost = 10;
    static constexpr std::uint32_t kAgainstCost = 40;

    explicit CrowdMap(const NavGrid& grid);

    // One agent in `cell` that wants to walk in direction `code` (0..7, sim/nav/flow_field.h; other codes are ignored).
    void add(std::uint32_t cell, std::uint8_t code) {
        if (code < 8) ++count_[static_cast<std::size_t>(cell) * 8 + code];
    }
    // Same as add(), for several threads at once.
    void addShared(std::uint32_t cell, std::uint8_t code) {
        if (code >= 8) return;
        std::atomic_ref<std::uint16_t>(count_[static_cast<std::size_t>(cell) * 8 + code]).fetch_add(1, std::memory_order_relaxed);
    }
    // Every agent has been added once more.
    void endSample() { ++samples_; }
    // Moves the averages halfway to the mean of the samples taken since the last call; costs change here only.
    void update() {
        updateCells(0, cellCount());
        endUpdate();
    }
    // The same in parts, on any threads: every cell once, then endUpdate().
    std::size_t cellCount() const { return count_.size() / 8; }
    void updateCells(std::size_t begin, std::size_t end);
    void endUpdate() { samples_ = 0; }

    void save(ByteWriter& w) const;
    void load(ByteReader& r);

    // Extra cost of a step in direction `code` that enters `cell`.
    std::uint32_t cost(std::uint32_t cell, std::uint8_t code) const;

private:
    static constexpr std::uint32_t kOne = 64; // level of one agent

    std::vector<std::uint16_t> count_; // [cell * 8 + code], since the last update
    std::vector<std::uint16_t> level_; // the averages, in 1 / kOne agent
    std::uint32_t samples_ = 0;
};

} // namespace throng::nav
