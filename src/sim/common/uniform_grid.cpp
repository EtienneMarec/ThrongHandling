#include "sim/common/uniform_grid.h"

#include <algorithm>

namespace throng {

template <typename CellOf>
void UniformGrid::buildFrom(std::size_t n, CellOf cellOf) {
    const std::size_t cellCount = static_cast<std::size_t>(dim_) * dim_;
    cellOf_.resize(n);
    start_.assign(cellCount + 1, 0);
    items_.resize(n);

    // Counting sort: count per cell, exclusive prefix sum, then scatter in index order (stable).
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t c = cellOf(i);
        cellOf_[i] = c;
        ++start_[c + 1];
    }
    for (std::size_t c = 0; c < cellCount; ++c) start_[c + 1] += start_[c];
    std::vector<std::uint32_t>& cursor = scratchCursor_;
    cursor.assign(start_.begin(), start_.end() - 1);
    for (std::size_t i = 0; i < n; ++i) items_[cursor[cellOf_[i]]++] = static_cast<std::uint32_t>(i);
}

void UniformGrid::configure(float side, float minCellSize) {
    const auto cells = static_cast<std::uint32_t>(side / (minCellSize * kCellMargin));
    dim_ = std::max<std::uint32_t>(1, cells);
    cellSize_ = side / static_cast<float>(dim_);
    invCellSize_ = 1.0f / cellSize_;
}

void UniformGrid::buildFromCells(std::span<const std::uint32_t> cellXY) {
    buildFrom(cellXY.size(), [&](std::size_t i) { return (cellXY[i] >> 16) * dim_ + (cellXY[i] & 0xFFFFu); });
}

void UniformGrid::build(std::span<const Vec2> positions, float side, float minCellSize) {
    configure(side, minCellSize);
    buildFrom(positions.size(), [&](std::size_t i) {
        return cellCoord(positions[i].y) * dim_ + cellCoord(positions[i].x);
    });
}

} // namespace throng
