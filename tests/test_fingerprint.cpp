#include "core/fingerprint.h"

#include <doctest/doctest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

using namespace throng;

TEST_CASE("FNV-1a 64 matches the published test vectors") {
    Fnv1a64 empty;
    CHECK(empty.value() == 0xcbf29ce484222325ull);
    Fnv1a64 a;
    a.bytes("a");
    CHECK(a.value() == 0xaf63dc4c8601ec8cull);
    Fnv1a64 foobar;
    foobar.bytes("foobar");
    CHECK(foobar.value() == 0x85944171f73967e8ull);
}

TEST_CASE("fingerprint sees every bit of every field") {
    std::vector<AgentSnapshot> s = {{0, {1.0f, 2.0f}, {0.5f, -0.5f}}, {1, {3.0f, 4.0f}, {0.0f, 0.0f}}};
    const std::uint64_t base = fingerprint(s);
    CHECK(fingerprint(s) == base);

    auto changed = s;
    changed[1].velocity.x = -0.0f; // same value, different bits
    CHECK(fingerprint(changed) != base);

    changed = s;
    changed[0].position.y = std::nextafter(2.0f, 3.0f); // one ulp
    CHECK(fingerprint(changed) != base);

    changed = s;
    changed.pop_back();
    CHECK(fingerprint(changed) != base);
}

TEST_CASE("fingerprint rejects a snapshot not sorted by id") {
    std::vector<AgentSnapshot> s = {{1, {}, {}}, {0, {}, {}}};
    CHECK_THROWS_AS(fingerprint(s), std::invalid_argument);
}

TEST_CASE("firstDifference names the first diverging agent and field") {
    std::vector<AgentSnapshot> a = {{0, {1.0f, 2.0f}, {}}, {1, {3.0f, 4.0f}, {}}, {2, {5.0f, 6.0f}, {}}};
    auto b = a;
    CHECK_FALSE(firstDifference(a, b).found);

    b[1].velocity.y = 1.0f;
    b[2].position.x = 0.0f;
    const Divergence d = firstDifference(a, b);
    CHECK(d.found);
    CHECK(d.index == 1);
    CHECK(d.agentId == 1);
    CHECK(d.field == "velocity.y");

    b = a;
    b.pop_back();
    CHECK(firstDifference(a, b).field == "count");
}
