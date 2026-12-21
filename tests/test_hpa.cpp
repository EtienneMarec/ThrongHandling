#include "nav_test_util.h"
#include "sim/nav/city.h"
#include "sim/nav/hpa.h"

#include <doctest/doctest.h>

#include <vector>

using namespace throng;
using namespace throng::test;
using nav::HpaGraph;
using nav::HpaSearch;

TEST_CASE("HPA*: legal paths in the city, never shorter than optimal and close to it") {
    const NavGrid g = city::generate(300.0f, 5);
    for (const std::uint32_t size : {8u, 16u, 32u}) {
        const HpaGraph graph(g, size);
        HpaSearch search(graph);
        std::vector<std::uint32_t> path;
        double ratioSum = 0.0;
        std::uint32_t pairs = 0;
        for (std::uint32_t i = 0; i < 30; ++i) {
            const std::uint32_t a = randomWalkable(g, i, 11), b = randomWalkable(g, i, 12);
            const std::vector<std::uint32_t> ref = dijkstra(g, a);
            search.begin(a, b);
            std::uint64_t used = 0;
            REQUIRE(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::Found);
            search.path(path);
            bool legal = false;
            const std::uint32_t cost = walkCost(g, path, a, b, legal);
            INFO("cluster " << size << ", pair " << i);
            CHECK(legal);
            CHECK(cost == search.cost());
            CHECK(cost >= ref[b]);
            CHECK(cost <= ref[b] + ref[b] / 2 + 40); // never far off: a few detours through transitions
            if (ref[b] > 0) {
                ratioSum += static_cast<double>(cost) / ref[b];
                ++pairs;
            }
        }
        INFO("cluster " << size);
        MESSAGE("cluster " << size << ": mean cost / optimal " << ratioSum / pairs);
        CHECK(ratioSum / pairs < 1.06);
    }
}

TEST_CASE("HPA*: start and goal in the same cluster, start equal to goal") {
    const NavGrid g = city::generate(200.0f, 2);
    const HpaGraph graph(g, 16);
    HpaSearch search(graph);
    std::vector<std::uint32_t> path;
    std::uint64_t used = 0;
    for (std::uint32_t i = 0; i < 40; ++i) {
        const std::uint32_t a = randomWalkable(g, i, 21);
        const std::uint32_t ax = g.cellX(a), ay = g.cellY(a);
        const std::uint32_t bx = ax / 16 * 16 + (ax + 5) % 16, by = ay / 16 * 16 + (ay + 3) % 16;
        if (bx >= g.width || by >= g.height || !g.walkable(g.index(bx, by))) continue;
        const std::uint32_t b = g.index(bx, by);
        search.begin(a, b);
        REQUIRE(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::Found);
        search.path(path);
        bool legal = false;
        CHECK(walkCost(g, path, a, b, legal) == search.cost());
        CHECK(legal);
        CHECK(search.cost() >= dijkstra(g, a)[b]);
    }
    const std::uint32_t a = randomWalkable(g, 0, 22);
    search.begin(a, a);
    REQUIRE(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::Found);
    search.path(path);
    CHECK(path == std::vector<std::uint32_t>{a});
    CHECK(search.cost() == 0);
}

TEST_CASE("HPA*: a search cut into slices of any size finds the same path with the same work") {
    const NavGrid g = city::generate(250.0f, 8);
    const HpaGraph graph(g, 16);
    HpaSearch whole(graph), sliced(graph);
    std::vector<std::uint32_t> p1, p2;
    for (std::uint32_t i = 0; i < 10; ++i) {
        const std::uint32_t a = randomWalkable(g, i, 13), b = randomWalkable(g, i, 14);
        std::uint64_t used1 = 0, used2 = 0;
        whole.begin(a, b);
        whole.run(0xFFFFFFFFu, used1);
        whole.path(p1);
        sliced.begin(a, b);
        const std::uint32_t slice = 1 + i * 13;
        std::uint64_t before = 0;
        while (sliced.run(slice, used2) == HpaSearch::Status::Running) {
            CHECK(used2 - before <= slice);
            before = used2;
        }
        sliced.path(p2);
        CHECK(p1 == p2);
        CHECK(used1 == used2);
    }
}

TEST_CASE("HPA*: no path to a closed room, to a wall, or outside the grid") {
    NavGrid g;
    g.reset(40, 40, 1.0f);
    for (std::uint32_t k = 10; k <= 22; ++k) { // a closed ring across four 16-cell clusters
        g.blocked[g.index(k, 10)] = g.blocked[g.index(k, 22)] = g.blocked[g.index(10, k)] = g.blocked[g.index(22, k)] = 1;
    }
    const HpaGraph graph(g, 16);
    HpaSearch search(graph);
    std::uint64_t used = 0;
    search.begin(g.index(1, 1), g.index(15, 15));
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::NoPath);
    search.begin(g.index(15, 15), g.index(1, 1));
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::NoPath);
    search.begin(g.index(1, 1), g.index(10, 10));
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::NoPath);
    search.begin(g.index(1, 1), 1600);
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::NoPath);
    search.begin(g.index(1, 1), g.index(38, 38));
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::Found);
    search.begin(g.index(12, 12), g.index(20, 20)); // inside the ring, across clusters
    CHECK(search.run(0xFFFFFFFFu, used) == HpaSearch::Status::Found);
}
