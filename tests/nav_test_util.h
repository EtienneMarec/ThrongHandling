#pragma once

// Helpers shared by the path-finding tests.

#include "core/rng.h"
#include "sim/nav/astar.h"

#include <queue>
#include <vector>

namespace throng::test {

// Reference: Dijkstra over the same steps and costs (step + extra cost of the entered cell), cost from `start` to
// every cell (kNoCell if unreachable).
inline std::vector<std::uint32_t> dijkstra(const NavGrid& g, std::uint32_t start) {
    std::vector<std::uint32_t> dist(g.blocked.size(), nav::kNoCell);
    using Item = std::pair<std::uint32_t, std::uint32_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> q;
    dist[start] = 0;
    q.push({0, start});
    while (!q.empty()) {
        const auto [d, c] = q.top();
        q.pop();
        if (d != dist[c]) continue;
        nav::forEachStep(g, c, [&](std::uint32_t n, std::uint32_t step) {
            const std::uint32_t nd = d + step + g.extra[n];
            if (nd < dist[n]) {
                dist[n] = nd;
                q.push({nd, n});
            }
        });
    }
    return dist;
}

inline std::uint32_t randomWalkable(const NavGrid& g, std::uint32_t i, std::uint32_t stream) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const auto c = static_cast<std::uint32_t>(rng::bits(99, i, attempt, stream) % g.blocked.size());
        if (g.walkable(c)) return c;
    }
}

// Checks that `path` is a legal walk from a to b and returns its cost.
inline std::uint32_t walkCost(const NavGrid& g, const std::vector<std::uint32_t>& path, std::uint32_t a, std::uint32_t b,
                       bool& legal) {
    legal = !path.empty() && path.front() == a && path.back() == b;
    std::uint32_t cost = 0;
    for (std::size_t k = 0; legal && k + 1 < path.size(); ++k) {
        std::uint32_t step = 0;
        nav::forEachStep(g, path[k], [&](std::uint32_t n, std::uint32_t s) {
            if (n == path[k + 1]) step = s;
        });
        legal = step != 0 && g.walkable(path[k]); // a step forEachStep allows: walkable, no corner cut
        cost += step + g.extra[path[k + 1]];
    }
    return cost;
}

} // namespace throng::test
