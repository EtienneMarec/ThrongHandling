#pragma once

#include "core/bytes.h"
#include "core/vec2.h"
#include "sim/nav/astar.h"
#include "sim/nav/crowd_map.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <span>
#include <vector>

// Flow fields (one per destination, shared by every agent going there): Dijkstra from the destination over the
// whole grid, with the steps and costs of A*. Each walkable cell keeps the direction of the next cell on a shortest
// path to the destination (its parent in the shortest-path tree), one byte per cell. Following the directions from
// any reachable cell walks a shortest path, step by step, never through a wall or a wall corner.
//
// Built in slices like A*: run(budget) settles at most `budget` cells. Deterministic: integer costs, ties broken
// by (cost, cell index), and a cell's parent changes only on a strictly shorter cost.

namespace throng::nav {

inline constexpr std::uint8_t kUnreached = 0xFF; // no path to the destination (or not settled yet)
inline constexpr std::uint8_t kArrived = 8;      // the destination cell itself

// Unit vector of a direction code 0..7 (E, W, N, S, NE, NW, SE, SW); {0, 0} for any other code.
Vec2 directionVector(std::uint8_t code);
// Code of the step from cell `from` to the adjacent cell `to`.
std::uint8_t directionCode(const NavGrid& grid, std::uint32_t from, std::uint32_t to);
// The cell one step from `cell` in direction `code`.
std::uint32_t stepCell(const NavGrid& grid, std::uint32_t cell, std::uint8_t code);

struct FlowField {
    std::uint32_t destination = kNoCell;
    std::vector<std::uint8_t> direction; // per cell
    bool complete = false;

    void save(ByteWriter& w) const;
    void load(ByteReader& r);
};

class FlowFieldBuilder {
public:
    enum class Status { Running, Done };

    explicit FlowFieldBuilder(const NavGrid& grid);

    // Starts filling `field` for `destination`, with the costs of `crowd` on top if given. The field must outlive the
    // build; the costs must not change before its end.
    void begin(FlowField& field, std::uint32_t destination, const CrowdMap* crowd = nullptr);
    // The same towards the nearest of several destinations, for the caller (field.destination is the first one).
    void begin(FlowField& field, std::span<const std::uint32_t> destinations, const CrowdMap* crowd = nullptr);
    // Settles at most `budget` cells; adds them to `used`. Done marks the field complete.
    Status run(std::uint32_t budget, std::uint64_t& used);

    // A build under way, without its field; load() goes on with it in `field`.
    void save(ByteWriter& w) const;
    void load(ByteReader& r, FlowField& field, const CrowdMap* crowd);

private:
    struct Open {
        std::uint32_t cost, cell;
    };
    static bool later(const Open& a, const Open& b) { return a.cost != b.cost ? a.cost > b.cost : a.cell > b.cell; }

    const NavGrid* grid_;
    FlowField* field_ = nullptr;
    const CrowdMap* crowd_ = nullptr;
    std::vector<std::uint32_t> cost_;  // valid when seen_[c] == search_
    std::vector<std::uint32_t> seen_;
    std::vector<std::uint32_t> closed_;
    std::vector<Open> open_;
    std::uint32_t search_ = 0;
    Status status_ = Status::Done;
};

} // namespace throng::nav
