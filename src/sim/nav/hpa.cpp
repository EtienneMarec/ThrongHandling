#include "sim/nav/hpa.h"

#include <algorithm>

namespace throng::nav {

// ---------------------------------------------------------------------------------------------------------------
// ClusterDijkstra

ClusterDijkstra::ClusterDijkstra(std::uint32_t maxCells)
    : cost_(maxCells, 0), parent_(maxCells, kNoCell), seen_(maxCells, 0), closed_(maxCells, 0) {}

std::uint32_t ClusterDijkstra::local(std::uint32_t cell) const {
    return (grid_->cellY(cell) - rect_.y0) * rect_.w + (grid_->cellX(cell) - rect_.x0);
}

std::uint32_t ClusterDijkstra::global(std::uint32_t l) const {
    return grid_->index(rect_.x0 + l % rect_.w, rect_.y0 + l / rect_.w);
}

void ClusterDijkstra::begin(const NavGrid& grid, const ClusterRect& rect, std::uint32_t source, bool backward) {
    if (++search_ == 0) {
        std::fill(seen_.begin(), seen_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        search_ = 1;
    }
    grid_ = &grid;
    rect_ = rect;
    backward_ = backward;
    open_.clear();
    status_ = Status::Running;
    if (!grid.walkable(source)) return; // nothing reachable: the first run() finishes
    const std::uint32_t l = local(source);
    seen_[l] = search_;
    cost_[l] = 0;
    parent_[l] = kNoCell;
    open_.push_back({0, l});
}

ClusterDijkstra::Status ClusterDijkstra::run(std::uint32_t budget, std::uint64_t& used) {
    std::uint32_t done = 0;
    while (status_ == Status::Running && done < budget) {
        if (open_.empty()) {
            status_ = Status::Done;
            break;
        }
        std::pop_heap(open_.begin(), open_.end(), later);
        const Open top = open_.back();
        open_.pop_back();
        if (closed_[top.local] == search_ || top.cost != cost_[top.local]) continue;
        closed_[top.local] = search_;
        ++done;
        const std::uint32_t cell = global(top.local);
        forEachStep(*grid_, cell, [&](std::uint32_t next, std::uint32_t step) {
            if (!rect_.contains(grid_->cellX(next), grid_->cellY(next))) return;
            const std::uint32_t l = local(next);
            if (closed_[l] == search_) return;
            // Forward: the path enters next. Backward: the path goes next -> cell, it enters cell.
            const std::uint32_t c = top.cost + step + grid_->extra[backward_ ? cell : next];
            if (seen_[l] == search_ && c >= cost_[l]) return;
            seen_[l] = search_;
            cost_[l] = c;
            parent_[l] = cell;
            open_.push_back({c, l});
            std::push_heap(open_.begin(), open_.end(), later);
        });
    }
    if (status_ == Status::Running && open_.empty()) status_ = Status::Done;
    used += done;
    return status_;
}

std::uint32_t ClusterDijkstra::cost(std::uint32_t cell) const {
    if (!rect_.contains(grid_->cellX(cell), grid_->cellY(cell))) return kNoCell;
    const std::uint32_t l = local(cell);
    return closed_[l] == search_ ? cost_[l] : kNoCell;
}

void ClusterDijkstra::path(std::uint32_t cell, std::vector<std::uint32_t>& out) const {
    const std::size_t first = out.size();
    for (std::uint32_t c = cell; c != kNoCell; c = parent_[local(c)]) out.push_back(c);
    if (!backward_) std::reverse(out.begin() + static_cast<std::ptrdiff_t>(first), out.end());
}

// ---------------------------------------------------------------------------------------------------------------
// HpaGraph

std::uint32_t HpaGraph::clusterOf(std::uint32_t cell) const {
    return (grid_->cellY(cell) / size_) * clustersX_ + grid_->cellX(cell) / size_;
}

ClusterRect HpaGraph::rect(std::uint32_t cluster) const {
    const std::uint32_t cx = cluster % clustersX_, cy = cluster / clustersX_;
    ClusterRect r;
    r.x0 = cx * size_;
    r.y0 = cy * size_;
    r.w = std::min(size_, grid_->width - r.x0);
    r.h = std::min(size_, grid_->height - r.y0);
    return r;
}

HpaGraph::HpaGraph(const NavGrid& grid, std::uint32_t clusterSize) : grid_(&grid), size_(clusterSize) {
    clustersX_ = (grid.width + size_ - 1) / size_;
    clustersY_ = (grid.height + size_ - 1) / size_;
    const std::uint32_t clusters = clustersX_ * clustersY_;

    // Transitions. nodeOfCell gives each transition cell one node, even when two entrances share it.
    std::vector<std::uint32_t> nodeOfCell(grid.blocked.size(), kNoCell);
    struct Link {
        std::uint32_t a, b; // nodes on either side of a border
    };
    std::vector<Link> links;
    auto nodeAt = [&](std::uint32_t cell) {
        if (nodeOfCell[cell] == kNoCell) {
            nodeOfCell[cell] = static_cast<std::uint32_t>(nodeCell_.size());
            nodeCell_.push_back(cell);
        }
        return nodeOfCell[cell];
    };
    // One border segment: cells a(k), b(k) for k in [0, n), walkable pairs form entrances.
    auto scan = [&](std::uint32_t n, auto&& cellA, auto&& cellB) {
        std::uint32_t k = 0;
        while (k < n) {
            if (!grid.walkable(cellA(k)) || !grid.walkable(cellB(k))) {
                ++k;
                continue;
            }
            std::uint32_t end = k;
            while (end < n && grid.walkable(cellA(end)) && grid.walkable(cellB(end))) ++end;
            const std::uint32_t length = end - k;
            if (length < kWideEntrance) {
                const std::uint32_t m = k + length / 2;
                links.push_back({nodeAt(cellA(m)), nodeAt(cellB(m))});
            } else {
                // One cell in from each end: the end cells touch the wall, and cost extra to enter.
                links.push_back({nodeAt(cellA(k + 1)), nodeAt(cellB(k + 1))});
                links.push_back({nodeAt(cellA(end - 2)), nodeAt(cellB(end - 2))});
            }
            k = end;
        }
    };
    for (std::uint32_t cy = 0; cy < clustersY_; ++cy) {
        for (std::uint32_t cx = 0; cx < clustersX_; ++cx) {
            const ClusterRect r = rect(cy * clustersX_ + cx);
            if (cx + 1 < clustersX_) { // border with the cluster on the right
                const std::uint32_t xa = r.x0 + r.w - 1;
                scan(r.h, [&](std::uint32_t k) { return grid.index(xa, r.y0 + k); },
                     [&](std::uint32_t k) { return grid.index(xa + 1, r.y0 + k); });
            }
            if (cy + 1 < clustersY_) { // border with the cluster above
                const std::uint32_t ya = r.y0 + r.h - 1;
                scan(r.w, [&](std::uint32_t k) { return grid.index(r.x0 + k, ya); },
                     [&](std::uint32_t k) { return grid.index(r.x0 + k, ya + 1); });
            }
        }
    }

    // Nodes by cluster, ascending ids.
    clusterNodesBegin_.assign(clusters + 1, 0);
    for (const std::uint32_t cell : nodeCell_) ++clusterNodesBegin_[clusterOf(cell) + 1];
    for (std::uint32_t c = 0; c < clusters; ++c) clusterNodesBegin_[c + 1] += clusterNodesBegin_[c];
    clusterNodes_.resize(nodeCell_.size());
    {
        std::vector<std::uint32_t> cursor(clusterNodesBegin_.begin(), clusterNodesBegin_.end() - 1);
        for (std::uint32_t n = 0; n < nodeCell_.size(); ++n) clusterNodes_[cursor[clusterOf(nodeCell_[n])]++] = n;
    }

    // Edges, per node: border steps, then paths inside the cluster.
    std::vector<std::vector<Edge>> out(nodeCell_.size());
    std::vector<std::uint32_t> cells;
    auto addEdge = [&](std::uint32_t from, std::uint32_t to, std::uint32_t cost) {
        out[from].push_back({to, cost, static_cast<std::uint32_t>(paths_.size()),
                             static_cast<std::uint32_t>(paths_.size() + cells.size())});
        paths_.insert(paths_.end(), cells.begin(), cells.end());
    };
    for (const Link& l : links) {
        const std::uint32_t ca = nodeCell_[l.a], cb = nodeCell_[l.b];
        cells = {ca, cb};
        addEdge(l.a, l.b, kStraightCost + grid.extra[cb]);
        cells = {cb, ca};
        addEdge(l.b, l.a, kStraightCost + grid.extra[ca]);
    }
    ClusterDijkstra search(size_ * size_);
    for (std::uint32_t c = 0; c < clusters; ++c) {
        const ClusterRect r = rect(c);
        for (std::uint32_t i = clusterNodesBegin_[c]; i < clusterNodesBegin_[c + 1]; ++i) {
            const std::uint32_t from = clusterNodes_[i];
            search.begin(grid, r, nodeCell_[from], false);
            search.run(0xFFFFFFFFu, buildWork_);
            for (std::uint32_t j = clusterNodesBegin_[c]; j < clusterNodesBegin_[c + 1]; ++j) {
                const std::uint32_t to = clusterNodes_[j];
                const std::uint32_t cost = search.cost(nodeCell_[to]);
                if (to == from || cost == kNoCell) continue;
                cells.clear();
                search.path(nodeCell_[to], cells);
                addEdge(from, to, cost);
            }
        }
    }

    edgeBegin_.assign(nodeCell_.size() + 1, 0);
    for (std::uint32_t n = 0; n < nodeCell_.size(); ++n) {
        edgeBegin_[n + 1] = edgeBegin_[n] + static_cast<std::uint32_t>(out[n].size());
        for (const Edge& e : out[n]) {
            edgeTo_.push_back(e.to);
            edgeCost_.push_back(e.cost);
            edgePathBegin_.push_back(e.pathBegin);
            edgePathEnd_.push_back(e.pathEnd);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// HpaSearch

HpaSearch::HpaSearch(const HpaGraph& graph)
    : graph_(&graph), fromStart_(graph.clusterSize() * graph.clusterSize()),
      toGoal_(graph.clusterSize() * graph.clusterSize()), goalNode_(graph.nodeCount()),
      g_(graph.nodeCount() + 1, 0), parentEdge_(graph.nodeCount() + 1, 0), parentNode_(graph.nodeCount() + 1, 0),
      seen_(graph.nodeCount() + 1, 0), closed_(graph.nodeCount() + 1, 0) {}

void HpaSearch::begin(std::uint32_t start, std::uint32_t goal) {
    const NavGrid& grid = graph_->grid();
    start_ = start;
    goal_ = goal;
    cost_ = 0;
    direct_ = false;
    if (start >= grid.blocked.size() || goal >= grid.blocked.size() || !grid.walkable(start) || !grid.walkable(goal)) {
        phase_ = Phase::Finished;
        status_ = Status::NoPath;
        return;
    }
    fromStart_.begin(grid, graph_->rect(graph_->clusterOf(start)), start, false);
    phase_ = Phase::Start;
    status_ = Status::Running;
}

void HpaSearch::push(std::uint32_t node, std::uint32_t g, std::uint32_t parentEdge, std::uint32_t parentNode) {
    if (closed_[node] == search_) return;
    if (seen_[node] == search_ && g >= g_[node]) return;
    seen_[node] = search_;
    g_[node] = g;
    parentEdge_[node] = parentEdge;
    parentNode_[node] = parentNode;
    const std::uint32_t h = node == goalNode_ ? 0 : octile(graph_->grid(), graph_->nodeCell_[node], goal_);
    open_.push_back({g + h, h, node, g});
    std::push_heap(open_.begin(), open_.end(), later);
}

void HpaSearch::startAbstract() {
    if (++search_ == 0) {
        std::fill(seen_.begin(), seen_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        search_ = 1;
    }
    open_.clear();
    const std::uint32_t sc = graph_->clusterOf(start_);
    // The direct route inside the start's cluster, when the goal is in it.
    const std::uint32_t direct = fromStart_.cost(goal_);
    if (direct != kNoCell) push(goalNode_, direct, kFromStart, kNoCell);
    for (std::uint32_t i = graph_->clusterNodesBegin_[sc]; i < graph_->clusterNodesBegin_[sc + 1]; ++i) {
        const std::uint32_t node = graph_->clusterNodes_[i];
        const std::uint32_t c = fromStart_.cost(graph_->nodeCell_[node]);
        if (c != kNoCell) push(node, c, kFromStart, kNoCell);
    }
}

HpaSearch::Status HpaSearch::run(std::uint32_t budget, std::uint64_t& used) {
    std::uint64_t spent = 0;
    while (status_ == Status::Running && spent < budget) {
        const auto left = static_cast<std::uint32_t>(budget - spent);
        if (phase_ == Phase::Start) {
            if (fromStart_.run(left, spent) == ClusterDijkstra::Status::Running) break;
            toGoal_.begin(graph_->grid(), graph_->rect(graph_->clusterOf(goal_)), goal_, true);
            phase_ = Phase::Goal;
        } else if (phase_ == Phase::Goal) {
            if (toGoal_.run(left, spent) == ClusterDijkstra::Status::Running) break;
            startAbstract();
            phase_ = Phase::Abstract;
        } else {
            if (open_.empty()) {
                status_ = Status::NoPath;
                phase_ = Phase::Finished;
                break;
            }
            std::pop_heap(open_.begin(), open_.end(), later);
            const Open top = open_.back();
            open_.pop_back();
            if (closed_[top.node] == search_ || top.g != g_[top.node]) continue;
            closed_[top.node] = search_;
            ++spent;
            if (top.node == goalNode_) {
                cost_ = top.g;
                direct_ = parentEdge_[goalNode_] == kFromStart;
                status_ = Status::Found;
                phase_ = Phase::Finished;
                break;
            }
            for (std::uint32_t e = graph_->edgeBegin_[top.node]; e < graph_->edgeBegin_[top.node + 1]; ++e) {
                push(graph_->edgeTo_[e], top.g + graph_->edgeCost_[e], e, top.node);
            }
            // A node in the goal's cluster: the route on to the goal inside that cluster.
            const std::uint32_t toGoal = toGoal_.cost(graph_->nodeCell_[top.node]);
            if (toGoal != kNoCell) push(goalNode_, top.g + toGoal, kNoCell, top.node);
        }
    }
    used += spent;
    return status_;
}

void HpaSearch::path(std::vector<std::uint32_t>& cells) const {
    cells.clear();
    if (status_ != Status::Found) return;
    if (direct_) {
        fromStart_.path(goal_, cells);
        return;
    }
    // Abstract nodes from the last one before the goal back to the first one after the start.
    std::vector<std::uint32_t> chain;
    for (std::uint32_t n = parentNode_[goalNode_]; n != kNoCell; n = parentNode_[n]) chain.push_back(n);
    std::reverse(chain.begin(), chain.end());
    fromStart_.path(graph_->nodeCell_[chain.front()], cells);
    for (std::size_t k = 1; k < chain.size(); ++k) {
        const std::uint32_t e = parentEdge_[chain[k]];
        cells.insert(cells.end(), graph_->paths_.begin() + graph_->edgePathBegin_[e] + 1,
                     graph_->paths_.begin() + graph_->edgePathEnd_[e]);
    }
    std::vector<std::uint32_t> tail;
    toGoal_.path(graph_->nodeCell_[chain.back()], tail);
    cells.insert(cells.end(), tail.begin() + 1, tail.end());
}

} // namespace throng::nav
