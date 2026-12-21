#pragma once

#include "core/vec2.h"

#include <cstdint>
#include <vector>

// Navigation grid of step 5: the world cut into square cells, each walkable or a wall. Cell (x, y) covers
// [x, x + 1) x [y, y + 1) times cellSize; index = y * width + x. Everything outside the grid is a wall.
// Entering a cell costs the step (sim/nav/astar.h) plus the cell's extra cost: path searches use it to keep routes
// off the walls.

namespace throng {

struct NavGrid {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float cellSize = 1.0f;
    std::vector<std::uint8_t> blocked; // 1 = wall, per cell
    std::vector<std::uint8_t> extra;   // extra cost to enter the cell, per cell

    void reset(std::uint32_t w, std::uint32_t h, float size) {
        width = w;
        height = h;
        cellSize = size;
        blocked.assign(static_cast<std::size_t>(w) * h, 0);
        extra.assign(static_cast<std::size_t>(w) * h, 0);
    }

    std::uint32_t index(std::uint32_t x, std::uint32_t y) const { return y * width + x; }
    std::uint32_t cellX(std::uint32_t cell) const { return cell % width; }
    std::uint32_t cellY(std::uint32_t cell) const { return cell / width; }

    bool walkable(std::int64_t x, std::int64_t y) const {
        return x >= 0 && y >= 0 && x < width && y < height && blocked[index(static_cast<std::uint32_t>(x),
                                                                              static_cast<std::uint32_t>(y))] == 0;
    }
    bool walkable(std::uint32_t cell) const { return blocked[cell] == 0; }

    // Cell containing p, clamped to the grid.
    std::uint32_t cellAt(Vec2 p) const {
        auto coord = [&](float v, std::uint32_t n) {
            const auto c = static_cast<std::int64_t>(v / cellSize);
            return c < 0 ? 0u : (c >= n ? n - 1 : static_cast<std::uint32_t>(c));
        };
        return index(coord(p.x, width), coord(p.y, height));
    }
    Vec2 center(std::uint32_t cell) const {
        return {(static_cast<float>(cellX(cell)) + 0.5f) * cellSize, (static_cast<float>(cellY(cell)) + 0.5f) * cellSize};
    }

    std::size_t walkableCount() const {
        std::size_t n = 0;
        for (std::uint8_t b : blocked) n += b == 0;
        return n;
    }
};

} // namespace throng
