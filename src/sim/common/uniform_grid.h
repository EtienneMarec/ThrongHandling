#pragma once

#include "core/vec2.h"
#include "sim/common/job_system.h"

#include <cstdint>
#include <span>
#include <vector>

// Uniform grid over the square world, rebuilt from scratch every tick by a counting sort (no hash map, no
// allocation once warm). Cells are at least `minCellSize` wide, so all neighbors closer than that distance are
// in the 3x3 block of cells around an agent. Inside a cell, agents are stored in ascending index order.

namespace throng {

class UniformGrid {
public:
    // A 0.1 % margin above the neighbor radius: float rounding of p / cellSize can move an agent into the next
    // cell only within a few ulps of a border, never across a whole margin, so no neighbor is ever missed.
    static constexpr float kCellMargin = 1.001f;

    void build(std::span<const Vec2> positions, float side, float minCellSize);

    // Sets the cells that build() would use for this world, without sorting anything.
    void configure(float side, float minCellSize);
    // Same counting sort as build(), from cell coordinates already known per agent, packed as cx | cy << 16
    // (each as given by cellCoord), with the cells set by configure().
    void buildFromCells(std::span<const std::uint32_t> cellXY);

    // The same items() and cells as buildFromCells, built by the threads of `jobs`, then afterBand(begin, end) is
    // called for consecutive ranges of items() that together cover all of it, each as soon as its range is final
    // (from any worker, concurrently). The result is the unique order by (cell, agent index), so it does not depend
    // on the thread count:
    //   1. agents are split into chunks of consecutive indices; each chunk counts its agents per band (a band is a
    //      run of whole rows of cells);
    //   2. a prefix sum over (band, chunk) gives each chunk where its agents of each band go;
    //   3. each chunk moves its agents to their band, in index order;
    //   4. each band sorts its own agents by cell with a counting sort (stable, so still in index order), then
    //      calls afterBand.
    template <typename AfterBand>
    void buildFromCellsParallel(std::span<const std::uint32_t> cellXY, JobSystem& jobs, AfterBand&& afterBand);

    std::uint32_t dim() const { return dim_; }
    float cellSize() const { return cellSize_; }
    float invCellSize() const { return invCellSize_; }
    std::uint32_t cellCoord(float v) const {
        const auto c = static_cast<std::int64_t>(v * invCellSize_);
        return c < 0 ? 0u : (c >= dim_ ? dim_ - 1 : static_cast<std::uint32_t>(c));
    }
    // Agent indices of cell (cx, cy), ascending.
    std::span<const std::uint32_t> cell(std::uint32_t cx, std::uint32_t cy) const {
        const std::uint32_t c = cy * dim_ + cx;
        return {items_.data() + start_[c], items_.data() + start_[c + 1]};
    }

    // Agent indices in cell order: cell c holds items()[start .. end) as given by forEachNearbyRow.
    std::span<const std::uint32_t> items() const { return items_; }

    // Calls f(begin, end) for each of the up to 3 rows of the 3x3 block around p. Cells of a row are consecutive
    // in cell order, so each row is one range of items(): data stored in that order is read contiguously.
    template <typename F>
    void forEachNearbyRow(Vec2 p, F&& f) const {
        const std::uint32_t cx = cellCoord(p.x);
        const std::uint32_t cy = cellCoord(p.y);
        const std::uint32_t x0 = cx == 0 ? 0 : cx - 1, x1 = cx + 1 < dim_ ? cx + 1 : cx;
        const std::uint32_t y0 = cy == 0 ? 0 : cy - 1, y1 = cy + 1 < dim_ ? cy + 1 : cy;
        for (std::uint32_t y = y0; y <= y1; ++y) f(start_[y * dim_ + x0], start_[y * dim_ + x1 + 1]);
    }

    // The same rows as forEachNearbyRow, for an agent in cell (cx, cy), written to begin[r], end[r]; returns how
    // many (1 to 3).
    std::uint32_t nearbyRows(std::uint32_t cx, std::uint32_t cy, std::uint32_t* begin, std::uint32_t* end) const {
        const std::uint32_t x0 = cx == 0 ? 0 : cx - 1, x1 = cx + 1 < dim_ ? cx + 1 : cx;
        const std::uint32_t y0 = cy == 0 ? 0 : cy - 1, y1 = cy + 1 < dim_ ? cy + 1 : cy;
        std::uint32_t rows = 0;
        for (std::uint32_t y = y0; y <= y1; ++y, ++rows) {
            begin[rows] = start_[y * dim_ + x0];
            end[rows] = start_[y * dim_ + x1 + 1];
        }
        return rows;
    }

    // Calls f(span of agent indices) for each of the up to 9 cells around position p.
    template <typename F>
    void forEachNearbyCell(Vec2 p, F&& f) const {
        const std::uint32_t cx = cellCoord(p.x);
        const std::uint32_t cy = cellCoord(p.y);
        const std::uint32_t x0 = cx == 0 ? 0 : cx - 1, x1 = cx + 1 < dim_ ? cx + 1 : cx;
        const std::uint32_t y0 = cy == 0 ? 0 : cy - 1, y1 = cy + 1 < dim_ ? cy + 1 : cy;
        for (std::uint32_t y = y0; y <= y1; ++y)
            for (std::uint32_t x = x0; x <= x1; ++x) f(cell(x, y));
    }

private:
    template <typename CellOf>
    void buildFrom(std::size_t n, CellOf cellOf);
    // Sizes the scratch memory of buildFromCellsParallel; allocates only when n or the thread count changes.
    void prepareParallel(std::size_t n, std::uint32_t threads);
    // Steps 1-3 of buildFromCellsParallel: band of each agent moved to bandItems_ / bandCells_.
    void spreadToBands(std::span<const std::uint32_t> cellXY, JobSystem& jobs);
    // Step 4 for band b: writes items_ and start_ of its cells, returns its range of items_.
    void sortBand(std::uint32_t band, std::uint32_t worker, std::size_t& begin, std::size_t& end);

    std::uint32_t dim_ = 1;
    float cellSize_ = 1.0f;
    float invCellSize_ = 1.0f;
    std::vector<std::uint32_t> cellOf_; // per agent
    std::vector<std::uint32_t> start_;  // per cell, plus one: items_[start_[c] .. start_[c+1]) are in cell c
    std::vector<std::uint32_t> items_;  // agent indices sorted by cell, ascending inside a cell
    std::vector<std::uint32_t> scratchCursor_;

    // Parallel build.
    std::size_t parallelN_ = 0;
    std::uint32_t parallelThreads_ = 0;
    std::uint32_t chunks_ = 0, chunkSize_ = 0;
    std::uint32_t bands_ = 0, rowsPerBand_ = 0;
    std::vector<std::uint32_t> chunkBand_;  // [chunk * bands_ + band]: count, then where the chunk's next one goes
    std::vector<std::uint32_t> bandStart_;  // per band, plus one: first item of the band
    std::vector<std::uint32_t> bandItems_;  // agent indices grouped by band, in index order inside a band
    std::vector<std::uint32_t> bandCells_;  // their cells
    std::vector<std::vector<std::uint32_t>> bandCursor_; // per worker, one counter per cell of a band
};

template <typename AfterBand>
void UniformGrid::buildFromCellsParallel(std::span<const std::uint32_t> cellXY, JobSystem& jobs,
                                         AfterBand&& afterBand) {
    prepareParallel(cellXY.size(), jobs.threadCount());
    spreadToBands(cellXY, jobs);
    jobs.run(bands_, [&](std::uint32_t band, std::uint32_t worker) {
        std::size_t begin = 0, end = 0;
        sortBand(band, worker, begin, end);
        if (begin < end) afterBand(begin, end);
    });
}

} // namespace throng
