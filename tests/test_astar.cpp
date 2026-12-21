#include "core/rng.h"
#include "sim/nav/astar.h"
#include "sim/nav/city.h"

#include <doctest/doctest.h>

#include <queue>
#include <vector>

using namespace throng;
using nav::AStar;

namespace {

// Reference: Dijkstra over the same steps and costs (step + extra cost of the entered cell), cost from `start` to
// every cell (kNoCell if unreachable).
std::vector<std::uint32_t> dijkstra(const NavGrid& g, std::uint32_t start) {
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

std::uint32_t randomWalkable(const NavGrid& g, std::uint32_t i, std::uint32_t stream) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const auto c = static_cast<std::uint32_t>(rng::bits(99, i, attempt, stream) % g.blocked.size());
        if (g.walkable(c)) return c;
    }
}

// Checks that `path` is a legal walk from a to b and returns its cost.
std::uint32_t walkCost(const NavGrid& g, const std::vector<std::uint32_t>& path, std::uint32_t a, std::uint32_t b,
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

} // namespace

TEST_CASE("A*: legal, optimal paths in the city (against Dijkstra), never through a wall or a wall corner") {
    const NavGrid g = city::generate(250.0f, 5);
    AStar search(g);
    std::vector<std::uint32_t> path;
    for (std::uint32_t i = 0; i < 40; ++i) {
        const std::uint32_t a = randomWalkable(g, i, 1), b = randomWalkable(g, i, 2);
        const std::vector<std::uint32_t> ref = dijkstra(g, a);
        search.begin(a, b);
        std::uint64_t used = 0;
        REQUIRE(search.run(0xFFFFFFFFu, used) == AStar::Status::Found);
        search.path(path);
        bool legal = false;
        const std::uint32_t cost = walkCost(g, path, a, b, legal);
        INFO("pair " << i);
        CHECK(legal);
        CHECK(cost == search.cost());
        CHECK(cost == ref[b]);
        CHECK(used <= g.walkableCount());
    }
}

TEST_CASE("A*: a search cut into slices of any size finds the same path with the same expansions") {
    const NavGrid g = city::generate(200.0f, 8);
    AStar whole(g), sliced(g);
    std::vector<std::uint32_t> p1, p2;
    for (std::uint32_t i = 0; i < 10; ++i) {
        const std::uint32_t a = randomWalkable(g, i, 3), b = randomWalkable(g, i, 4);
        std::uint64_t used1 = 0, used2 = 0;
        whole.begin(a, b);
        whole.run(0xFFFFFFFFu, used1);
        whole.path(p1);
        sliced.begin(a, b);
        std::uint32_t slices = 0;
        while (sliced.run(1 + i * 7, used2) == AStar::Status::Running) ++slices;
        sliced.path(p2);
        CHECK(p1 == p2);
        CHECK(used1 == used2);
        CHECK(slices + 1 >= used1 / (1 + i * 7));
    }
}

TEST_CASE("A*: no path to a wall, to a closed room, or from outside the grid") {
    NavGrid g;
    g.reset(20, 20, 1.0f);
    for (std::uint32_t k = 5; k <= 9; ++k) { // a closed 5x5 ring around (7, 7)
        g.blocked[g.index(k, 5)] = g.blocked[g.index(k, 9)] = g.blocked[g.index(5, k)] = g.blocked[g.index(9, k)] = 1;
    }
    AStar search(g);
    std::uint64_t used = 0;
    search.begin(g.index(1, 1), g.index(7, 7));
    CHECK(search.run(0xFFFFFFFFu, used) == AStar::Status::NoPath);
    search.begin(g.index(1, 1), g.index(5, 5));
    CHECK(search.run(0xFFFFFFFFu, used) == AStar::Status::NoPath);
    search.begin(g.index(1, 1), 400);
    CHECK(search.run(0xFFFFFFFFu, used) == AStar::Status::NoPath);
    search.begin(g.index(1, 1), g.index(18, 18));
    CHECK(search.run(0xFFFFFFFFu, used) == AStar::Status::Found);
}

TEST_CASE("A*: a diagonal between two wall cells that touch at a corner is not a passage") {
    NavGrid g;
    g.reset(4, 4, 1.0f);
    // Walls at (1, 0) and (0, 1): (0, 0) is closed in, even though (1, 1) touches it by a corner.
    g.blocked[g.index(1, 0)] = g.blocked[g.index(0, 1)] = 1;
    AStar search(g);
    std::uint64_t used = 0;
    search.begin(g.index(0, 0), g.index(3, 3));
    CHECK(search.run(100, used) == AStar::Status::NoPath);
}
