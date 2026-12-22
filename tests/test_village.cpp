#include "core/rng.h"
#include "nav_test_util.h"
#include "sim/village/reservations.h"
#include "sim/village/village.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

using namespace throng;
using namespace throng::village;

namespace {

constexpr std::uint64_t kSeeds[] = {1, 2, 3, 4, 5, 101, 102, 103, 104, 105};

std::uint32_t draw(std::uint32_t id, std::uint32_t tick, std::uint32_t stream, std::uint32_t n) {
    return static_cast<std::uint32_t>(rng::bits(42, id, tick, stream) % n);
}

bool belongs(ObjectKind kind, Role role) {
    switch (role) {
    case Role::Square: return kind == ObjectKind::Bench;
    case Role::Home: return kind == ObjectKind::Bed || kind == ObjectKind::Counter || kind == ObjectKind::Table || kind == ObjectKind::Washstand;
    case Role::Workshop: return kind == ObjectKind::Workplace || kind == ObjectKind::Counter;
    case Role::Tavern: return kind == ObjectKind::Counter || kind == ObjectKind::Table;
    }
    return false;
}

} // namespace

TEST_CASE("village: everyone has a bed and a workplace of their own, close enough") {
    for (const std::uint64_t seed : kSeeds) {
        CAPTURE(seed);
        const Village v = village::generate(200.0f, 10000, seed);
        REQUIRE(v.inhabitants.size() == 10000);
        std::vector<std::uint32_t> given(v.objects.size(), 0);
        std::uint32_t tooFar = 0, wrongKind = 0;
        for (const Inhabitant& i : v.inhabitants) {
            REQUIRE(i.bed < v.objects.size());
            REQUIRE(i.workplace < v.objects.size());
            wrongKind += v.objects[i.bed].kind != ObjectKind::Bed || v.objects[i.workplace].kind != ObjectKind::Workplace;
            ++given[i.bed];
            ++given[i.workplace];
            const Vec2 d = v.grid.center(v.objects[i.bed].cell) - v.grid.center(v.objects[i.workplace].cell);
            tooFar += lengthSquared(d) > kMaxCommute * kMaxCommute;
        }
        CHECK(wrongKind == 0);
        CHECK(tooFar == 0);
        std::uint32_t overbooked = 0;
        for (std::size_t o = 0; o < given.size(); ++o) overbooked += given[o] > v.objects[o].places;
        CHECK(overbooked == 0);
    }
}

TEST_CASE("village: objects stand on open cells that everyone can reach, in the right building") {
    for (const std::uint64_t seed : kSeeds) {
        CAPTURE(seed);
        const Village v = village::generate(200.0f, 10000, seed);
        const std::vector<std::uint32_t> reach = test::dijkstra(v.grid, 0);
        std::set<std::uint32_t> cells;
        std::uint32_t bad = 0, roles[4] = {}, next = 0;
        for (std::uint32_t b = 0; b < v.buildings.size(); ++b) {
            const Building& building = v.buildings[b];
            ++roles[static_cast<std::uint32_t>(building.role)];
            CHECK(building.firstObject == next);
            next += building.objectCount;
            CHECK(building.objectCount > 0);
            for (const SmartObject& o : v.objectsOf(b)) {
                const std::uint32_t x = v.grid.cellX(o.cell), y = v.grid.cellY(o.cell);
                const bool inside = x >= building.x && x < building.x + 30 && y >= building.y && y < building.y + 30;
                bad += !inside || o.building != b || o.places == 0 || !v.grid.walkable(o.cell) || reach[o.cell] == nav::kNoCell;
                bad += !belongs(o.kind, building.role);
                cells.insert(o.cell);
            }
        }
        CHECK(bad == 0);
        CHECK(next == v.objects.size());
        CHECK(cells.size() == v.objects.size()); // one object per cell
        const std::uint32_t homes = roles[1], workshops = roles[2], taverns = roles[3];
        CHECK(taverns >= 1);
        CHECK((homes > workshops ? homes - workshops : workshops - homes) <= 1);
        MESSAGE("seed " << seed << ": " << roles[0] << " squares, " << homes << " homes, " << workshops << " workshops, "
                        << taverns << " taverns, " << v.objects.size() << " objects, "
                        << int(v.objects[v.inhabitants[0].bed].places) << " places per bed, "
                        << int(v.objects[v.inhabitants[0].workplace].places) << " per workplace");
    }
}

TEST_CASE("village: same seed, same village; another seed, another one; too small, refused") {
    const Village a = village::generate(200.0f, 3000, 7), b = village::generate(200.0f, 3000, 7), c = village::generate(200.0f, 3000, 8);
    const auto same = [](const Village& p, const Village& q) {
        return std::equal(p.inhabitants.begin(), p.inhabitants.end(), q.inhabitants.begin(), q.inhabitants.end(),
                          [](const Inhabitant& i, const Inhabitant& j) { return i.bed == j.bed && i.workplace == j.workplace; }) &&
               std::equal(p.objects.begin(), p.objects.end(), q.objects.begin(), q.objects.end(),
                          [](const SmartObject& i, const SmartObject& j) {
                              return i.cell == j.cell && i.kind == j.kind && i.places == j.places;
                          });
    };
    CHECK(same(a, b));
    CHECK_FALSE(same(a, c));
    CHECK_THROWS_AS(village::generate(40.0f, 100, 1), std::invalid_argument);
}

TEST_CASE("reservations: first come first served in ascending id, one place each") {
    const std::vector<SmartObject> objects = {{0, 0, 0, ObjectKind::Bench, 1}, {1, 0, 0, ObjectKind::Table, 2}};
    Reservations r(objects, 4);
    std::vector<std::uint32_t> refused, lost;
    r.grant(std::vector<Request>{{0, 0}, {1, 0}, {2, 1}, {3, 1}}, 10, refused);
    CHECK(refused == std::vector<std::uint32_t>{1});
    CHECK_FALSE(r.hasRoom(0));
    CHECK_FALSE(r.hasRoom(1));

    // A refusal keeps the place held; a place given frees the previous one, for the next ids of the same call.
    refused.clear();
    r.release(3);
    r.grant(std::vector<Request>{{0, 1}, {1, 0}, {2, 0}}, 20, refused);
    CHECK(refused == std::vector<std::uint32_t>{2});
    CHECK(r.holding(0).object == 1);
    CHECK(r.holding(1).object == 0);
    CHECK(r.holding(2).object == 1);

    // Only those who have not arrived lose their place, at the tick given.
    CHECK(r.arrive(0));
    CHECK_FALSE(r.arrive(3));
    r.expire(9, lost);
    CHECK(lost.empty());
    r.expire(10, lost);
    CHECK(lost == std::vector<std::uint32_t>{2});
    r.expire(20, lost);
    CHECK(lost == std::vector<std::uint32_t>{2, 1});
    CHECK(r.holding(0).inUse());
    CHECK(r.check() == "");
    CHECK_THROWS_AS(r.grant(std::vector<Request>{{2, 0}, {1, 0}}, 30, refused), std::invalid_argument);
}

TEST_CASE("reservations: each room knows how many of its objects have room, by need") {
    const std::vector<SmartObject> objects = {{0, 0, 0, ObjectKind::Bench, 1}, {1, 0, 0, ObjectKind::Table, 2},
                                              {2, 0, 0, ObjectKind::Counter, 1}, {3, 0, 2, ObjectKind::Table, 1}};
    Reservations r(objects, 4);
    std::vector<std::uint32_t> refused, lost;
    CHECK(r.openInRoom(0, Need::Social) == 2);
    CHECK(r.openInRoom(0, Need::Hunger) == 1);
    CHECK(r.openInRoom(1, Need::Social) == 0); // a room without objects
    CHECK(r.openInRoom(2, Need::Social) == 1);
    r.grant(std::vector<Request>{{0, 0}, {1, 1}, {2, 3}}, 10, refused);
    CHECK(r.openInRoom(0, Need::Social) == 1); // the table still has a place
    CHECK(r.openInRoom(2, Need::Social) == 0);
    r.grant(std::vector<Request>{{0, 1}}, 20, refused); // frees the bench, fills the table
    CHECK(r.openInRoom(0, Need::Social) == 1);
    r.expire(10, lost);
    CHECK(lost == std::vector<std::uint32_t>{1, 2});
    CHECK(r.openInRoom(0, Need::Social) == 2);
    CHECK(r.openInRoom(0, Need::Hunger) == 1);
    CHECK(r.openInRoom(2, Need::Social) == 1);
    CHECK(r.check() == "");
}

TEST_CASE("reservations: the audit sees every kind of conflict") {
    const std::vector<std::uint8_t> places = {1, 2};
    const std::vector<Holding> two = {{0, 5}, {0, kNone}, {}};
    CHECK(audit(places, std::vector<std::uint8_t>{2, 0}, two) != "");                                // too many holders
    CHECK(audit(places, std::vector<std::uint8_t>{0, 1}, std::vector<Holding>(3)) != "");            // nobody holds it
    CHECK(audit(places, std::vector<std::uint8_t>{0, 0}, std::vector<Holding>{{1, 5}}) != "");       // not counted
    CHECK(audit(places, std::vector<std::uint8_t>{0, 0}, std::vector<Holding>{{2, 5}}) != "");       // no such object
    CHECK(audit(places, std::vector<std::uint8_t>{0, 1}, std::vector<Holding>{{1, 5}, {}}) == "");
}

namespace {

struct RandomDay {
    std::vector<std::uint64_t> prints;
    std::uint64_t asked = 0, refused = 0, lost = 0, arrived = 0;
    std::uint32_t conflicts = 0;     // ticks with a broken rule
    std::uint32_t differences = 0;   // ticks where the plain model below disagrees
};

// 3,000 people who ask for random objects among 400, arrive or not, and leave at random; next to it, the same rules on
// plain sets, one request after the other.
RandomDay randomDay(std::uint32_t threads) {
    constexpr std::uint32_t kPeople = 3000, kObjects = 400, kTicks = 1200, kPatience = 90;
    std::vector<SmartObject> objects;
    for (std::uint32_t o = 0; o < kObjects; ++o)
        objects.push_back({o, 0, 0, ObjectKind::Bench, static_cast<std::uint8_t>(1 + draw(o, 0, 1, 8))});
    Reservations r(objects, kPeople);
    JobSystem jobs(threads);
    std::vector<std::set<std::uint32_t>> model(kObjects);
    std::map<std::uint32_t, Holding> held;
    const auto modelRelease = [&](std::uint32_t id) {
        if (held.count(id)) model[held[id].object].erase(id);
        held.erase(id);
    };

    RandomDay out;
    std::vector<std::vector<Request>> perTask;
    std::vector<Request> requests;
    std::vector<std::uint32_t> refused, lost;
    for (std::uint32_t tick = 0; tick < kTicks; ++tick) {
        lost.clear();
        r.expire(tick, lost);
        out.lost += lost.size();
        for (std::uint32_t id = 0; id < kPeople; ++id)
            if (held.count(id) && held[id].expires != kNone && held[id].expires <= tick) modelRelease(id);

        for (std::uint32_t id = 0; id < kPeople; ++id) {
            const std::uint32_t event = draw(id, tick, 2, 200);
            if (event == 0) {
                r.release(id);
                modelRelease(id);
            } else if (event < 3) {
                out.arrived += r.arrive(id);
                if (held.count(id)) held[id].expires = kNone;
            }
        }

        // They only ask for what has room when they look: several of them can still want the same last place.
        gatherRequests(jobs, kPeople, perTask, requests, [&](std::uint32_t id, std::vector<Request>& ask) {
            if ((tick + id) % 30 != 0) return;
            const std::uint32_t object = draw(id, tick, 3, kObjects);
            if (r.hasRoom(object)) ask.push_back({id, object});
        });
        out.asked += requests.size();
        refused.clear();
        r.grant(requests, tick + kPatience, refused);
        out.refused += refused.size();
        for (const Request& q : requests) {
            if (held.count(q.inhabitant) && held[q.inhabitant].object == q.object) {
                if (held[q.inhabitant].expires != kNone) held[q.inhabitant].expires = tick + kPatience;
            } else if (model[q.object].size() < objects[q.object].places) {
                modelRelease(q.inhabitant);
                model[q.object].insert(q.inhabitant);
                held[q.inhabitant] = {q.object, tick + kPatience};
            }
        }

        out.conflicts += r.check() != "";
        bool same = true;
        for (std::uint32_t id = 0; id < kPeople; ++id) {
            const Holding expected = held.count(id) ? held[id] : Holding{};
            same = same && r.holding(id).object == expected.object && r.holding(id).expires == expected.expires;
        }
        out.differences += !same;
        Fnv1a64 h;
        r.hash(h);
        out.prints.push_back(h.value());
    }
    return out;
}

} // namespace

TEST_CASE("reservations: random requests never conflict, same bits on 1, 2 and 6 threads") {
    const RandomDay one = randomDay(1);
    CHECK(one.conflicts == 0);
    CHECK(one.differences == 0);
    // Otherwise the test would prove nothing.
    CHECK(one.refused > 1000);
    CHECK(one.lost > 1000);
    CHECK(one.arrived > 1000);
    MESSAGE(one.asked << " requests, " << one.refused << " refused, " << one.lost << " expired, " << one.arrived << " arrivals");
    for (const std::uint32_t threads : {2u, 6u}) {
        const RandomDay many = randomDay(threads);
        CHECK(many.conflicts == 0);
        CHECK(many.prints == one.prints);
    }
}
