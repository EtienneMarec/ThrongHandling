#include "sim/village/village.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/nav/city.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kFirstTavern = 0;
constexpr std::uint32_t kFirstRole = 1;
constexpr std::uint32_t kSwap = 2;    // per inhabitant, tick = pass
constexpr std::uint32_t kRepair = 3;  // per inhabitant, tick = pass
constexpr std::uint32_t kShuffle = 4; // per inhabitant

constexpr std::uint32_t kSwapPasses = 8, kRepairPasses = 100;

// Uniform integer in [0, n).
std::uint32_t pick(std::uint64_t seed, std::uint32_t id, std::uint32_t pass, std::uint32_t stream, std::uint32_t n) {
    return static_cast<std::uint32_t>(((rng::bits(seed, id, pass, steer::kVillageBase + stream) >> 32) * n) >> 32);
}

// True for `chosen` of the indices 0 .. count - 1, evenly spread.
bool spread(std::uint64_t index, std::uint64_t chosen, std::uint64_t count) {
    return (index + 1) * chosen / count > index * chosen / count;
}

// Open cells of a block that touch no wall: doors and the way along the walls stay free.
std::vector<std::uint32_t> roomCells(const NavGrid& g, const Building& b) {
    std::vector<std::uint32_t> out;
    for (std::uint32_t y = b.y; y < b.y + city::kBlock; ++y)
        for (std::uint32_t x = b.x; x < b.x + city::kBlock; ++x)
            if (g.walkable(x, y) && g.extra[g.index(x, y)] == 0) out.push_back(g.index(x, y));
    return out;
}

// Blocks row by row, every other row backwards: two blocks that follow each other are neighbors.
std::vector<Building> findBlocks(const NavGrid& g) {
    std::vector<Building> out;
    const std::uint32_t period = city::kBlock + city::kStreet;
    if (g.width < period + city::kStreet) return out;
    const std::uint32_t perAxis = (g.width - city::kStreet) / period;
    for (std::uint32_t row = 0; row < perAxis; ++row) {
        for (std::uint32_t i = 0; i < perAxis; ++i) {
            const std::uint32_t column = row % 2 == 0 ? i : perAxis - 1 - i;
            Building b{Role::Square, city::kStreet + column * period, city::kStreet + row * period, 0, 0};
            if (!g.walkable(b.x, b.y)) b.role = Role::Home; // a corner of wall: a building; its role comes later
            out.push_back(b);
        }
    }
    return out;
}

// The two rooms on both sides of the inner wall of each building, and the squares.
std::vector<Room> findRooms(const NavGrid& g, const std::vector<Building>& buildings) {
    std::vector<Room> out;
    constexpr std::uint32_t n = city::kBlock;
    for (std::uint32_t i = 0; i < buildings.size(); ++i) {
        const Building& b = buildings[i];
        if (b.role == Role::Square) {
            out.push_back({i, b.x, b.y, n, n});
            continue;
        }
        for (std::uint32_t at = 1; at < n - 1; ++at) { // the inner wall: a line with only its door open
            std::uint32_t openAcross = 0, openAlong = 0;
            for (std::uint32_t k = 1; k < n - 1; ++k) {
                openAcross += g.walkable(b.x + at, b.y + k);
                openAlong += g.walkable(b.x + k, b.y + at);
            }
            if (openAcross <= city::kDoor) {
                out.push_back({i, b.x + 1, b.y + 1, at - 1, n - 2});
                out.push_back({i, b.x + at + 1, b.y + 1, n - 2 - at, n - 2});
            }
            if (openAlong <= city::kDoor) {
                out.push_back({i, b.x + 1, b.y + 1, n - 2, at - 1});
                out.push_back({i, b.x + 1, b.y + at + 1, n - 2, n - 2 - at});
            }
        }
    }
    return out;
}

// Taverns evenly spread, homes and workshops in turn between them: everyone can work near home.
void giveRoles(std::vector<Building>& blocks, std::uint64_t seed) {
    std::uint32_t count = 0;
    for (const Building& b : blocks) count += b.role != Role::Square;
    if (count < 3) throw std::invalid_argument("a village needs at least 3 buildings");
    const std::uint32_t taverns = std::max(1u, (count + kBuildingsPerTavern / 2) / kBuildingsPerTavern);
    const std::uint32_t shift = pick(seed, 0, 0, kFirstTavern, count);
    bool home = pick(seed, 0, 0, kFirstRole, 2) == 0;
    std::uint32_t index = 0;
    for (Building& b : blocks) {
        if (b.role == Role::Square) continue;
        if (spread((index++ + shift) % count, taverns, count)) {
            b.role = Role::Tavern;
        } else {
            b.role = home ? Role::Home : Role::Workshop;
            home = !home;
        }
    }
}

// Beds or workplaces: one object per cell at most, no more objects than needed, and places for everyone.
struct Supply {
    std::uint64_t cells = 0;   // of all the buildings of the role, counters, tables and washstands excepted
    std::uint64_t objects = 0;
    std::uint32_t places = 0;  // per object
    std::uint64_t next = 0;    // index of the next cell

    void plan(std::uint32_t inhabitants) {
        places = static_cast<std::uint32_t>(std::max<std::uint64_t>(1, (inhabitants + cells - 1) / cells));
        if (places > 255) throw std::invalid_argument("too many inhabitants for this village");
        objects = (inhabitants + places - 1) / places;
    }
};

bool isCounter(std::size_t indexInBuilding) { return indexInBuilding % kCounterEvery == kCounterEvery / 2; }
bool isWashstand(Role role, std::size_t indexInBuilding) { return role == Role::Home && indexInBuilding % kWashstandEvery == 1; }
// The two rules above come first.
bool isHomeTable(Role role, std::size_t indexInBuilding) { return role == Role::Home && indexInBuilding % kHomeTableEvery == 0; }

void placeObjects(Village& v, std::uint32_t inhabitants) {
    std::vector<std::vector<std::uint32_t>> cells;
    Supply beds, workplaces;
    for (const Building& b : v.buildings) {
        cells.push_back(roomCells(v.grid, b));
        if (b.role != Role::Home && b.role != Role::Workshop) continue;
        Supply& s = b.role == Role::Home ? beds : workplaces;
        for (std::size_t i = 0; i < cells.back().size(); ++i) s.cells += !isCounter(i) && !isWashstand(b.role, i) && !isHomeTable(b.role, i);
    }
    beds.plan(inhabitants);
    workplaces.plan(inhabitants);

    for (std::uint32_t index = 0; index < v.buildings.size(); ++index) {
        Building& b = v.buildings[index];
        b.firstObject = static_cast<std::uint32_t>(v.objects.size());
        const auto add = [&](std::uint32_t cell, ObjectKind kind, std::uint32_t places) {
            const auto room = std::find_if(v.rooms.begin(), v.rooms.end(), [&](const Room& r) {
                return r.building == index && r.contains(v.grid.cellX(cell), v.grid.cellY(cell));
            });
            v.objects.push_back({cell, index, static_cast<std::uint32_t>(room - v.rooms.begin()), kind, static_cast<std::uint8_t>(places)});
        };
        for (std::size_t i = 0; i < cells[index].size(); ++i) {
            const std::uint32_t cell = cells[index][i];
            if (b.role == Role::Square) {
                if (i % kBenchEvery == 0) add(cell, ObjectKind::Bench, kBenchPlaces);
            } else if (b.role == Role::Tavern) {
                if (i % 2 == 0) add(cell, ObjectKind::Counter, kCounterPlaces);
                else add(cell, ObjectKind::Table, kTablePlaces);
            } else if (isCounter(i)) {
                add(cell, ObjectKind::Counter, kCounterPlaces);
            } else if (isWashstand(b.role, i)) {
                add(cell, ObjectKind::Washstand, kWashstandPlaces);
            } else if (isHomeTable(b.role, i)) {
                add(cell, ObjectKind::Table, kTablePlaces);
            } else {
                const bool home = b.role == Role::Home;
                Supply& s = home ? beds : workplaces;
                if (spread(s.next++, s.objects, s.cells)) add(cell, home ? ObjectKind::Bed : ObjectKind::Workplace, s.places);
            }
        }
        b.objectCount = static_cast<std::uint32_t>(v.objects.size()) - b.firstObject;
    }
}

// Gives everyone a bed and a workplace at most kMaxCommute apart. Beds and workplaces are first matched in the order of
// the buildings, which keeps them close; then pairs of people swap their workplaces at random, as long as it is allowed.
void settle(Village& v, std::uint32_t count, std::uint64_t seed) {
    std::vector<Inhabitant>& people = v.inhabitants;
    people.assign(count, {kNone, kNone});
    std::uint32_t bed = 0, workplace = 0;
    for (std::uint32_t o = 0; o < v.objects.size(); ++o) {
        const SmartObject& object = v.objects[o];
        for (std::uint32_t p = 0; p < object.places; ++p) {
            if (object.kind == ObjectKind::Bed && bed < count) people[bed++].bed = o;
            if (object.kind == ObjectKind::Workplace && workplace < count) people[workplace++].workplace = o;
        }
    }

    const auto near = [&](std::uint32_t a, std::uint32_t b) {
        const Vec2 d = v.grid.center(v.objects[a].cell) - v.grid.center(v.objects[b].cell);
        return lengthSquared(d) <= kMaxCommute * kMaxCommute;
    };
    // Swaps unless that makes more people live too far from their work.
    const auto trySwap = [&](Inhabitant& a, Inhabitant& b) {
        const int now = near(a.bed, a.workplace) + near(b.bed, b.workplace);
        const int then = near(a.bed, b.workplace) + near(b.bed, a.workplace);
        if (then < now) return;
        std::swap(a.workplace, b.workplace);
    };
    for (std::uint32_t pass = 0; pass < kSwapPasses; ++pass)
        for (std::uint32_t i = 0; i < count; ++i) trySwap(people[i], people[pick(seed, i, pass, kSwap, count)]);
    // A swap may leave the other person too far instead: again, with other partners, until everyone is close.
    bool allNear = false;
    for (std::uint32_t pass = 0; pass < kRepairPasses && !allNear; ++pass) {
        allNear = true;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (near(people[i].bed, people[i].workplace)) continue;
            allNear = false;
            const std::uint32_t start = pick(seed, i, pass, kRepair, count);
            for (std::uint32_t k = 0; k < count && !near(people[i].bed, people[i].workplace); ++k)
                trySwap(people[i], people[(start + k) % count]);
        }
    }

    // Ids say nothing about where people live.
    for (std::uint32_t i = count; i > 1; --i) std::swap(people[i - 1], people[pick(seed, i, 0, kShuffle, i)]);
}

} // namespace

Village generate(float side, std::uint32_t inhabitants, std::uint64_t seed) {
    Village v;
    v.grid = city::generate(side, seed);
    v.buildings = findBlocks(v.grid);
    giveRoles(v.buildings, seed);
    v.rooms = findRooms(v.grid, v.buildings);
    placeObjects(v, inhabitants);
    settle(v, inhabitants, seed);
    return v;
}

} // namespace throng::village
