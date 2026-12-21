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

void UniformGrid::prepareParallel(std::size_t n, std::uint32_t threads) {
    // Enough bands and chunks that the shared task counter evens out the threads (8 tasks per thread), not so many
    // that the (chunk, band) table costs more than the agents.
    const std::uint32_t bands = std::min<std::uint32_t>(dim_, 8 * threads);
    const std::uint32_t rowsPerBand = (dim_ + bands - 1) / bands;
    if (n == parallelN_ && threads == parallelThreads_ && rowsPerBand == rowsPerBand_) return;
    parallelN_ = n;
    parallelThreads_ = threads;
    rowsPerBand_ = rowsPerBand;
    bands_ = (dim_ + rowsPerBand - 1) / rowsPerBand;
    chunks_ = static_cast<std::uint32_t>(std::min<std::size_t>(8 * threads, std::max<std::size_t>(1, n / 1024)));
    chunkSize_ = static_cast<std::uint32_t>((n + chunks_ - 1) / chunks_);
    chunkBand_.assign(static_cast<std::size_t>(chunks_) * bands_, 0);
    bandStart_.assign(bands_ + 1, 0);
    bandItems_.assign(n, 0);
    bandCells_.assign(n, 0);
    bandCursor_.assign(threads, std::vector<std::uint32_t>(static_cast<std::size_t>(rowsPerBand_) * dim_ + 1, 0));
    start_.assign(static_cast<std::size_t>(dim_) * dim_ + 1, 0);
    items_.assign(n, 0);
}

void UniformGrid::spreadToBands(std::span<const std::uint32_t> cellXY, JobSystem& jobs) {
    const std::size_t n = cellXY.size();
    const std::uint32_t bands = bands_, rowsPerBand = rowsPerBand_;
    jobs.run(chunks_, [&](std::uint32_t chunk, std::uint32_t) {
        std::uint32_t* count = chunkBand_.data() + static_cast<std::size_t>(chunk) * bands;
        std::fill(count, count + bands, 0u);
        const std::size_t end = std::min(n, static_cast<std::size_t>(chunk + 1) * chunkSize_);
        for (std::size_t i = static_cast<std::size_t>(chunk) * chunkSize_; i < end; ++i) {
            ++count[(cellXY[i] >> 16) / rowsPerBand];
        }
    });
    // Band by band, chunk by chunk: the agents of a band end up in index order.
    std::uint32_t next = 0;
    for (std::uint32_t b = 0; b < bands; ++b) {
        bandStart_[b] = next;
        for (std::uint32_t c = 0; c < chunks_; ++c) {
            std::uint32_t& slot = chunkBand_[static_cast<std::size_t>(c) * bands + b];
            const std::uint32_t count = slot;
            slot = next;
            next += count;
        }
    }
    bandStart_[bands] = next;
    jobs.run(chunks_, [&](std::uint32_t chunk, std::uint32_t) {
        std::uint32_t* cursor = chunkBand_.data() + static_cast<std::size_t>(chunk) * bands;
        const std::size_t end = std::min(n, static_cast<std::size_t>(chunk + 1) * chunkSize_);
        for (std::size_t i = static_cast<std::size_t>(chunk) * chunkSize_; i < end; ++i) {
            const std::uint32_t cy = cellXY[i] >> 16;
            const std::uint32_t k = cursor[cy / rowsPerBand]++;
            bandItems_[k] = static_cast<std::uint32_t>(i);
            bandCells_[k] = cy * dim_ + (cellXY[i] & 0xFFFFu);
        }
    });
}

void UniformGrid::sortBand(std::uint32_t band, std::uint32_t worker, std::size_t& begin, std::size_t& end) {
    const std::uint32_t firstCell = band * rowsPerBand_ * dim_;
    const std::uint32_t lastCell = band + 1 == bands_ ? dim_ * dim_ : (band + 1) * rowsPerBand_ * dim_;
    const std::uint32_t cells = lastCell - firstCell;
    begin = bandStart_[band];
    end = bandStart_[band + 1];
    std::uint32_t* cursor = bandCursor_[worker].data();
    std::fill(cursor, cursor + cells, 0u);
    for (std::size_t k = begin; k < end; ++k) ++cursor[bandCells_[k] - firstCell];
    auto next = static_cast<std::uint32_t>(begin);
    for (std::uint32_t c = 0; c < cells; ++c) {
        const std::uint32_t count = cursor[c];
        start_[firstCell + c] = next;
        cursor[c] = next;
        next += count;
    }
    if (band + 1 == bands_) start_[lastCell] = next;
    for (std::size_t k = begin; k < end; ++k) items_[cursor[bandCells_[k] - firstCell]++] = bandItems_[k];
}

} // namespace throng
