#pragma once

#include "core/bytes.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <vector>

// A* on the navigation grid (Hart, Nilsson, Raphael, 1968), 8 neighbors, written to be cut into slices: begin()
// sets up a search, run(budget) expands at most `budget` nodes and returns, the next run() goes on where it stopped.
// The budget counts node expansions, not time, so the same search takes the same slices on any machine.
//
// Deterministic by construction: integer costs (10 straight, 14 diagonal), the octile heuristic (consistent, so a
// closed node is never reopened), and ties in the open list broken by (f, h, cell index). A diagonal step is
// allowed only if both cells it passes by are walkable, so a path never cuts the corner of a wall.
//
// Memory: three words per grid cell, reused by every search (stamps, no clearing between searches). One instance
// per thread.

namespace throng::nav {

inline constexpr std::uint32_t kStraightCost = 10;
inline constexpr std::uint32_t kDiagonalCost = 14;
inline constexpr std::uint32_t kNoCell = 0xFFFFFFFFu;

// Octile distance between two cells, in the same units as the step costs.
std::uint32_t octile(const NavGrid& grid, std::uint32_t a, std::uint32_t b);

// Calls f(neighbor, stepCost) for each neighbor a path may step to from `cell`, in a fixed order.
template <typename F>
void forEachStep(const NavGrid& grid, std::uint32_t cell, F&& f) {
    const auto x = static_cast<std::int64_t>(grid.cellX(cell)), y = static_cast<std::int64_t>(grid.cellY(cell));
    const bool e = grid.walkable(x + 1, y), w = grid.walkable(x - 1, y);
    const bool n = grid.walkable(x, y + 1), s = grid.walkable(x, y - 1);
    const std::uint32_t width = grid.width;
    if (e) f(cell + 1, kStraightCost);
    if (w) f(cell - 1, kStraightCost);
    if (n) f(cell + width, kStraightCost);
    if (s) f(cell - width, kStraightCost);
    if (e && n && grid.walkable(x + 1, y + 1)) f(cell + width + 1, kDiagonalCost);
    if (w && n && grid.walkable(x - 1, y + 1)) f(cell + width - 1, kDiagonalCost);
    if (e && s && grid.walkable(x + 1, y - 1)) f(cell - width + 1, kDiagonalCost);
    if (w && s && grid.walkable(x - 1, y - 1)) f(cell - width - 1, kDiagonalCost);
}

class AStar {
public:
    enum class Status { Running, Found, NoPath };

    explicit AStar(const NavGrid& grid);

    // Starts a search from `start` to `goal` (both walkable; otherwise the next run() returns NoPath).
    void begin(std::uint32_t start, std::uint32_t goal);
    // Expands at most `budget` nodes. Adds the expansions done to `used`.
    Status run(std::uint32_t budget, std::uint64_t& used);
    Status status() const { return status_; }

    // After Found: the cells from start to goal, both included, and the path cost.
    void path(std::vector<std::uint32_t>& cells) const;
    std::uint32_t cost() const { return cost_; }

    // A search under way.
    void save(ByteWriter& w) const;
    void load(ByteReader& r);

private:
    struct Open {
        std::uint32_t f, h, cell, g;
    };
    static bool later(const Open& a, const Open& b) { // heap order: the smallest (f, h, cell) on top
        if (a.f != b.f) return a.f > b.f;
        if (a.h != b.h) return a.h > b.h;
        return a.cell > b.cell;
    }

    const NavGrid* grid_;
    std::vector<std::uint32_t> g_;      // best cost found so far, valid when seen_[c] == search_
    std::vector<std::uint32_t> parent_; // valid when seen_[c] == search_
    std::vector<std::uint32_t> seen_;   // search id that last reached the cell; + closed bit in closed_
    std::vector<std::uint32_t> closed_; // search id that closed the cell
    std::vector<Open> open_;            // binary heap, with stale entries (skipped when popped)
    std::uint32_t search_ = 0;
    std::uint32_t start_ = kNoCell, goal_ = kNoCell;
    std::uint32_t cost_ = 0;
    Status status_ = Status::NoPath;
};

} // namespace throng::nav
