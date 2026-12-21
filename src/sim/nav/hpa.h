#pragma once

#include "sim/nav/astar.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <vector>

// Hierarchical path-finding A* (HPA*; Botea, Müller, Schaeffer, "Near Optimal Hierarchical Path-Finding", 2004),
// one level, written to be cut into slices like nav::AStar.
//
// Built once (HpaGraph): the grid is cut into square clusters. Where two side-by-side clusters both have walkable
// cells along their shared border, each run of such cell pairs (an entrance) gets one transition (at its middle) or
// two (one cell in from its ends, from kWideEntrance cells on: the end cells touch a wall). A transition is two abstract nodes, one cell on each side, joined
// by one straight step. Inside a cluster, every pair of nodes that can reach each other without leaving it is joined
// by an edge whose cost and cells come from a Dijkstra search restricted to the cluster; the cells are stored, so a
// query never refines a path.
//
// A query (HpaSearch) connects the start to the nodes of its cluster (Dijkstra inside the cluster, from the start),
// connects the goal's cluster nodes to the goal (Dijkstra inside the cluster, backwards from the goal), then runs A*
// on the abstract graph (octile heuristic, ties by (f, h, node)). Start and goal in the same cluster: the direct
// path inside the cluster is a candidate too. The result is a legal grid path; its cost can exceed the optimal one
// (paths go through transitions, and only side steps cross a border).
//
// Costs are the grid's: step (10 or 14) plus the extra cost of the entered cell, so an edge's cost depends on its
// direction. Work units: cells settled by the two cluster searches plus abstract nodes expanded.

namespace throng::nav {

struct ClusterRect {
    std::uint32_t x0 = 0, y0 = 0, w = 0, h = 0;
    bool contains(std::uint32_t x, std::uint32_t y) const { return x >= x0 && y >= y0 && x < x0 + w && y < y0 + h; }
};

// Dijkstra restricted to one cluster, forward (cost from the source to each cell) or backward (cost from each cell
// to the source), in slices. Local arrays of the cluster's size, reused.
class ClusterDijkstra {
public:
    enum class Status { Running, Done };

    explicit ClusterDijkstra(std::uint32_t maxCells);

    void begin(const NavGrid& grid, const ClusterRect& rect, std::uint32_t source, bool backward);
    Status run(std::uint32_t budget, std::uint64_t& used);

    // After Done: cost between the source and `cell` (kNoCell if out of reach), and the cells of that path, in
    // walking order (source first going forward, source last going backward).
    std::uint32_t cost(std::uint32_t cell) const;
    void path(std::uint32_t cell, std::vector<std::uint32_t>& out) const;

private:
    struct Open {
        std::uint32_t cost, local;
    };
    static bool later(const Open& a, const Open& b) { return a.cost != b.cost ? a.cost > b.cost : a.local > b.local; }
    std::uint32_t local(std::uint32_t cell) const;
    std::uint32_t global(std::uint32_t local) const;

    const NavGrid* grid_ = nullptr;
    ClusterRect rect_;
    bool backward_ = false;
    std::vector<std::uint32_t> cost_, parent_, seen_, closed_; // per local cell; parent is a global cell
    std::vector<Open> open_;
    std::uint32_t search_ = 0;
    Status status_ = Status::Done;
};

class HpaGraph {
public:
    static constexpr std::uint32_t kWideEntrance = 6; // entrances this wide or wider get two transitions

    HpaGraph(const NavGrid& grid, std::uint32_t clusterSize);

    const NavGrid& grid() const { return *grid_; }
    std::uint32_t clusterSize() const { return size_; }
    std::uint32_t clusterOf(std::uint32_t cell) const;
    ClusterRect rect(std::uint32_t cluster) const;

    std::uint32_t nodeCount() const { return static_cast<std::uint32_t>(nodeCell_.size()); }
    std::uint32_t edgeCount() const { return static_cast<std::uint32_t>(edgeTo_.size()); }
    std::uint64_t buildWork() const { return buildWork_; } // cells settled while building the intra-cluster edges

    struct Edge {
        std::uint32_t to, cost, pathBegin, pathEnd; // cells of the edge in paths_[pathBegin, pathEnd), both ends in
    };

private:
    friend class HpaSearch;

    const NavGrid* grid_;
    std::uint32_t size_;
    std::uint32_t clustersX_ = 0, clustersY_ = 0;
    std::vector<std::uint32_t> nodeCell_;                 // per node
    std::vector<std::uint32_t> clusterNodesBegin_;        // per cluster + 1: its nodes in clusterNodes_
    std::vector<std::uint32_t> clusterNodes_;             // node ids, grouped by cluster, ascending
    std::vector<std::uint32_t> edgeBegin_;                // per node + 1: its edges (CSR)
    std::vector<std::uint32_t> edgeTo_, edgeCost_, edgePathBegin_, edgePathEnd_;
    std::vector<std::uint32_t> paths_;
    std::uint64_t buildWork_ = 0;
};

class HpaSearch {
public:
    enum class Status { Running, Found, NoPath };

    explicit HpaSearch(const HpaGraph& graph);

    void begin(std::uint32_t start, std::uint32_t goal);
    Status run(std::uint32_t budget, std::uint64_t& used);
    Status status() const { return status_; }

    // After Found: the cells from start to goal, both included, and the path cost.
    void path(std::vector<std::uint32_t>& cells) const;
    std::uint32_t cost() const { return cost_; }

private:
    enum class Phase { Start, Goal, Abstract, Finished };
    static constexpr std::uint32_t kFromStart = 0xFFFFFFFEu; // parent edge of a node reached from the start

    struct Open {
        std::uint32_t f, h, node, g;
    };
    static bool later(const Open& a, const Open& b) {
        if (a.f != b.f) return a.f > b.f;
        if (a.h != b.h) return a.h > b.h;
        return a.node > b.node;
    }
    void push(std::uint32_t node, std::uint32_t g, std::uint32_t parentEdge, std::uint32_t parentNode);
    void startAbstract();

    const HpaGraph* graph_;
    ClusterDijkstra fromStart_, toGoal_;
    std::uint32_t start_ = kNoCell, goal_ = kNoCell;
    std::uint32_t goalNode_ = 0; // virtual node id: graph nodeCount()
    Phase phase_ = Phase::Finished;
    Status status_ = Status::NoPath;
    std::uint32_t cost_ = 0;

    // Abstract A*: per node (+ the virtual goal), stamped.
    std::vector<std::uint32_t> g_, parentEdge_, parentNode_, seen_, closed_;
    std::vector<Open> open_;
    std::uint32_t search_ = 0;
    bool direct_ = false; // the best route is the direct one inside the start's cluster
};

} // namespace throng::nav
