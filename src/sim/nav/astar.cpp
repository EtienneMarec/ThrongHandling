#include "sim/nav/astar.h"

#include <algorithm>

namespace throng::nav {

std::uint32_t octile(const NavGrid& grid, std::uint32_t a, std::uint32_t b) {
    const std::uint32_t ax = grid.cellX(a), ay = grid.cellY(a), bx = grid.cellX(b), by = grid.cellY(b);
    const std::uint32_t dx = ax > bx ? ax - bx : bx - ax, dy = ay > by ? ay - by : by - ay;
    const std::uint32_t lo = std::min(dx, dy), hi = std::max(dx, dy);
    return kStraightCost * (hi - lo) + kDiagonalCost * lo;
}

AStar::AStar(const NavGrid& grid)
    : grid_(&grid), g_(grid.blocked.size(), 0), parent_(grid.blocked.size(), kNoCell),
      seen_(grid.blocked.size(), 0), closed_(grid.blocked.size(), 0) {}

void AStar::begin(std::uint32_t start, std::uint32_t goal) {
    if (++search_ == 0) { // stamps wrapped: clear them once every 2^32 searches
        std::fill(seen_.begin(), seen_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        search_ = 1;
    }
    start_ = start;
    goal_ = goal;
    cost_ = 0;
    open_.clear();
    if (start >= grid_->blocked.size() || goal >= grid_->blocked.size() || !grid_->walkable(start) ||
        !grid_->walkable(goal)) {
        status_ = Status::NoPath;
        return;
    }
    seen_[start] = search_;
    g_[start] = 0;
    parent_[start] = kNoCell;
    const std::uint32_t h = octile(*grid_, start, goal);
    open_.push_back({h, h, start, 0});
    status_ = Status::Running;
}

AStar::Status AStar::run(std::uint32_t budget, std::uint64_t& used) {
    std::uint32_t done = 0;
    while (status_ == Status::Running && done < budget) {
        if (open_.empty()) {
            status_ = Status::NoPath;
            break;
        }
        std::pop_heap(open_.begin(), open_.end(), later);
        const Open top = open_.back();
        open_.pop_back();
        if (closed_[top.cell] == search_ || top.g != g_[top.cell]) continue; // stale entry: not an expansion
        closed_[top.cell] = search_;
        ++done;
        if (top.cell == goal_) {
            cost_ = top.g;
            status_ = Status::Found;
            break;
        }
        forEachStep(*grid_, top.cell, [&](std::uint32_t next, std::uint32_t step) {
            if (closed_[next] == search_) return;
            const std::uint32_t g = top.g + step + grid_->extra[next];
            if (seen_[next] == search_ && g >= g_[next]) return;
            seen_[next] = search_;
            g_[next] = g;
            parent_[next] = top.cell;
            const std::uint32_t h = octile(*grid_, next, goal_);
            open_.push_back({g + h, h, next, g});
            std::push_heap(open_.begin(), open_.end(), later);
        });
    }
    used += done;
    return status_;
}

void AStar::path(std::vector<std::uint32_t>& cells) const {
    cells.clear();
    if (status_ != Status::Found) return;
    for (std::uint32_t c = goal_; c != kNoCell; c = parent_[c]) cells.push_back(c);
    std::reverse(cells.begin(), cells.end());
}

void AStar::save(ByteWriter& w) const {
    w.all(start_, goal_, cost_, status_, static_cast<std::uint32_t>(open_.size()));
    for (const Open& o : open_) w.all(o.f, o.h, o.cell, o.g);
    for (std::size_t c = 0; c < seen_.size(); ++c) {
        const bool seen = seen_[c] == search_;
        w.put(static_cast<std::uint8_t>(!seen ? 0 : closed_[c] == search_ ? 2 : 1));
        if (seen) w.all(g_[c], parent_[c]);
    }
}

void AStar::load(ByteReader& r) {
    std::uint32_t open = 0;
    r.all(start_, goal_, cost_, status_, open);
    open_.resize(open);
    for (Open& o : open_) r.all(o.f, o.h, o.cell, o.g);
    search_ = 1;
    for (std::size_t c = 0; c < seen_.size(); ++c) {
        const auto state = r.get<std::uint8_t>();
        seen_[c] = state > 0;
        closed_[c] = state > 1;
        if (state > 0) r.all(g_[c], parent_[c]);
    }
}

} // namespace throng::nav
