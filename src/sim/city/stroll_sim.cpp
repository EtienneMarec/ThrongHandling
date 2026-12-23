#include "sim/city/stroll_sim.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/nav/city.h"
#include "sim/nav/follow_path.h"
#include "sim/nav/walls.h"

#include <algorithm>
#include <cmath>

namespace throng {

namespace {

// Streams, added to steer::kNavBase; those below 500 belong to route_service.cpp.
constexpr std::uint32_t kPlaceCell = 500, kSpawnAt = 600, kOffsetX = 700, kOffsetY = 701, kGroup = 702, kGroupSize = 703, kNextPlace = 704, kFollow = 705,
                        kFollowFor = 706, kTurn = 707, kLaneX = 708, kLaneY = 709, kTie = 710, kBesideX = 720, kBesideY = 760; // the last two + attempt (< 40)

constexpr float kStrollSpeed = 0.8f * steer::kMaxSpeed; // the rest is for those who catch up
constexpr float kPlace = 4.0f;                          // m; a place is reached from this distance
constexpr float kCrossing = 1.5f;                       // m; so is the point one aims at on a crossroads
constexpr float kCut = 8.0f;                            // m; from here one may turn before the middle of a crossroads
constexpr float kLane = 2.0f;                           // m, on each side of the middle of the street
constexpr float kGroupShare = 0.4f;                     // of those who start: with 3.5 people on average, 70 % of the people are in a group
constexpr float kApart = 6.0f;                          // m; the first one of a group waits for those farther than this
constexpr float kNearby = 10.0f;                        // m; somebody to follow
constexpr float kFollowGap = 1.5f;                      // m
constexpr float kSeenAgain = 15.0f;                     // m; those who had lost their group stop searching
constexpr std::uint32_t kProgressEvery = 300;           // ticks
constexpr float kProgress = 1.0f;                       // m
constexpr std::uint32_t kSquare = 16;                   // cells, for the cache
constexpr std::uint32_t kJoinCells = 48;                // of a stored path, where one may join it
constexpr std::uint32_t kPeoplePerTask = 256;

constexpr std::uint32_t kStep = city::kBlock + city::kStreet;

std::uint32_t below(std::uint64_t bits, std::uint32_t n) { return static_cast<std::uint32_t>(((bits >> 32) * n) >> 32); }
std::uint32_t tasksFor(std::size_t n) { return static_cast<std::uint32_t>((n + kPeoplePerTask - 1) / kPeoplePerTask); }

std::uint32_t streetCell(const NavGrid& g, std::uint64_t seed, std::uint32_t who, std::uint32_t stream) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const std::uint32_t c = below(rng::bits(seed, who, attempt, steer::kNavBase + stream), static_cast<std::uint32_t>(g.blocked.size()));
        if (g.walkable(c) && city::isStreet(g.width, g.cellX(c), g.cellY(c))) return c;
    }
}

NavGrid streetsOnly(const ScenarioConfig& scenario) {
    NavGrid grid = city::generate(scenario.worldSide(), scenario.seed);
    city::shutBuildings(grid);
    return grid;
}

// Where the others of a group walk, seen from the first one: to the right, and behind. Two abreast.
constexpr Vec2 kPlaces[5] = {{0.0f, 0.0f}, {0.9f, 0.0f}, {0.0f, 1.1f}, {0.9f, 1.1f}, {0.0f, 2.2f}};

} // namespace

std::optional<Stroll> strollNamed(std::string_view name) {
    for (std::size_t k = 0; k < kStrollNames.size(); ++k)
        if (name == kStrollNames[k]) return static_cast<Stroll>(k);
    return std::nullopt;
}

StreetGraph::StreetGraph(const NavGrid& grid) : side_(grid.width < 2 * city::kStreet + city::kBlock ? 1 : (grid.width - city::kStreet) / kStep + 1) {}

Vec2 StreetGraph::center(std::uint32_t node) const {
    // The middle of a cell: a corner between four cells belongs to none of them.
    constexpr float kMiddle = static_cast<float>(city::kStreet / 2) + 0.5f;
    return Vec2{static_cast<float>(node % side_ * kStep) + kMiddle, static_cast<float>(node / side_ * kStep) + kMiddle} * city::kCellSize;
}

std::uint32_t StreetGraph::neighbors(std::uint32_t node, std::array<std::uint32_t, 4>& out) const {
    const std::uint32_t x = node % side_, y = node / side_;
    std::uint32_t n = 0;
    if (x + 1 < side_) out[n++] = node + 1;
    if (x > 0) out[n++] = node - 1;
    if (y + 1 < side_) out[n++] = node + side_;
    if (y > 0) out[n++] = node - side_;
    return n;
}

std::array<std::uint32_t, 2> StreetGraph::ends(Vec2 p) const {
    const auto x = static_cast<std::uint32_t>(p.x / city::kCellSize), y = static_cast<std::uint32_t>(p.y / city::kCellSize), last = side_ - 1;
    // The last street of each axis goes on to the edge of the world: it is wider.
    const std::uint32_t i = std::min(x / kStep, last), j = std::min(y / kStep, last);
    const bool alongX = y % kStep < city::kStreet || y >= last * kStep, alongY = x % kStep < city::kStreet || x >= last * kStep;
    const std::uint32_t node = j * side_ + i;
    if (alongX && !alongY) return {node, j * side_ + std::min(i + 1, last)};
    if (alongY && !alongX) return {node, std::min(j + 1, last) * side_ + i};
    if (alongX && alongY) return {node, node};
    // On a square: the corner of the quarter where they are, the only one that the fountain never hides.
    constexpr std::uint32_t kHalf = city::kStreet + city::kBlock / 2;
    const std::uint32_t corner = std::min(j + (y % kStep >= kHalf), last) * side_ + std::min(i + (x % kStep >= kHalf), last);
    return {corner, corner};
}

StrollSimulation::StrollSimulation(const ScenarioConfig& scenario, const RunOptions& options, Stroll how, std::uint32_t draw)
    : how_(how), citySeed_(scenario.seed), seed_(draw == 0 ? scenario.seed : rng::splitmix64(scenario.seed + draw)), budget_(options.pathBudget), jobs_(options.threads),
      grid_(streetsOnly(scenario)), search_(grid_), people_(scenario.agentCount), cells_(scenario.agentCount), positions_(scenario.agentCount),
      velocities_(scenario.agentCount), sorted_(scenario.agentCount), scratch_(options.threads) {
    side_ = static_cast<float>(grid_.width) * grid_.cellSize;
    places_.resize(std::max(2u, scenario.destinations));
    for (std::uint32_t d = 0; d < places_.size(); ++d) {
        places_[d] = streetCell(grid_, citySeed_, d, kPlaceCell);
        goals_.push_back(grid_.center(places_[d]));
    }
    streets_ = std::make_unique<StreetGraph>(grid_);
    if (how_ == Stroll::Fields) buildFields();
    if (how_ == Stroll::Hops) buildHops();
    squares_ = (grid_.width + kSquare - 1) / kSquare;
    if (has(Stroll::Cache)) cache_.resize(std::size_t{squares_} * squares_ * places_.size());

    const auto n = agentCount();
    const auto draw01 = [&](std::uint32_t id, std::uint32_t stream) { return rng::uniform01(seed_, id, 0, steer::kNavBase + stream); };
    for (std::uint32_t id = 0; id < n; ++id) {
        Person& p = people_[id];
        const std::uint32_t cell = streetCell(grid_, seed_, id, kSpawnAt);
        p.position = grid_.center(cell) + Vec2{0.8f * draw01(id, kOffsetX) - 0.4f, 0.8f * draw01(id, kOffsetY) - 0.4f} * grid_.cellSize;
        if (!has(Stroll::Groups) || draw01(id, kGroup) >= kGroupShare) continue;
        const std::uint32_t first = id, size = std::min(n - id, 2 + below(rng::bits(seed_, id, 0, steer::kNavBase + kGroupSize), 4));
        p.groupSize = static_cast<std::uint8_t>(size);
        for (std::uint32_t rank = 1; rank < size; ++rank) {
            Person& m = people_[++id];
            m.position = people_[first].position;
            for (std::uint32_t attempt = 0; attempt < 40; ++attempt) {
                const Vec2 beside = people_[first].position + Vec2{4.0f * draw01(id, kBesideX + attempt) - 2.0f, 4.0f * draw01(id, kBesideY + attempt) - 2.0f};
                if (!isOpen(grid_, beside) || !nav::clearLine(grid_, people_[first].position, beside)) continue;
                m.position = beside;
                break;
            }
            m.groupSize = static_cast<std::uint8_t>(size);
            m.rank = static_cast<std::uint8_t>(rank);
            m.leader = first;
            m.lastSeen = people_[first].position;
            begin(m, Walk::Behind);
        }
    }
    for (std::uint32_t id = 0; id < n; ++id)
        if (people_[id].rank == 0) nextTrip(id);
}

void StrollSimulation::buildFields() {
    fields_.resize(places_.size());
    std::vector<std::uint64_t> work(places_.size(), 0);
    jobs_.run(static_cast<std::uint32_t>(places_.size()), [&](std::uint32_t d, std::uint32_t) {
        nav::FlowFieldBuilder builder(grid_);
        builder.begin(fields_[d], places_[d]);
        while (builder.run(1u << 30, work[d]) == nav::FlowFieldBuilder::Status::Running) {}
    });
    for (const std::uint64_t w : work) stats_.setupWork += w;
}

void StrollSimulation::buildHops() {
    // Breadth first from every crossroads. Between two streets as short as each other, the seed chooses: else everybody would take the same one.
    const std::uint32_t n = streets_->count();
    nextNode_.assign(std::size_t{n} * n, 0);
    nodeSteps_.assign(std::size_t{n} * n, 0xFFFF);
    jobs_.run(n, [&](std::uint32_t to, std::uint32_t) {
        std::uint16_t* const steps = &nodeSteps_[std::size_t{to} * n];
        std::vector<std::uint32_t> order{to};
        std::array<std::uint32_t, 4> around{};
        steps[to] = 0;
        nextNode_[std::size_t{to} * n + to] = static_cast<std::uint16_t>(to);
        for (std::size_t k = 0; k < order.size(); ++k) {
            const std::uint32_t node = order[k], count = streets_->neighbors(node, around);
            std::array<std::uint32_t, 4> closer{};
            std::uint32_t choices = 0;
            for (std::uint32_t c = 0; c < count; ++c) {
                if (steps[around[c]] == 0xFFFF) {
                    steps[around[c]] = static_cast<std::uint16_t>(steps[node] + 1);
                    order.push_back(around[c]);
                } else if (steps[around[c]] < steps[node]) {
                    closer[choices++] = around[c];
                }
            }
            if (choices > 0) nextNode_[std::size_t{to} * n + node] = static_cast<std::uint16_t>(closer[below(rng::bits(citySeed_, node, to, steer::kNavBase + kTie), choices)]);
        }
    });
}

std::size_t StrollSimulation::memoryBytes() const {
    std::size_t bytes = (nextNode_.capacity() + nodeSteps_.capacity()) * sizeof(std::uint16_t) + cache_.capacity() * sizeof(cache_[0]);
    for (const auto& path : known_) bytes += path.capacity() * sizeof(std::uint32_t);
    for (const auto& field : fields_) bytes += field.direction.capacity();
    for (const Person& p : people_) bytes += p.path.capacity() * sizeof(std::uint32_t);
    return bytes;
}

// --- plan(): one thread, ascending id ---

void StrollSimulation::begin(Person& p, Walk walk) {
    p.walk = walk;
    p.waitingSince = kNone;
    p.checkTick = tick_;
    p.checkpoint = p.position;
}

void StrollSimulation::nextTrip(std::uint32_t id) {
    Person& p = people_[id];
    p.leader = kNone;
    p.start = p.position;
    p.walked = 0.0f;
    if (how_ == Stroll::Streets) {
        nextStreet(id);
        return;
    }
    const auto n = static_cast<std::uint32_t>(places_.size());
    std::uint32_t place = below(rng::bits(seed_, id, tick_, steer::kNavBase + kNextPlace), n);
    if (how_ == Stroll::OnePlace && p.place != 0) place = 0;
    p.place = place == p.place ? (place + 1) % n : place;
    ask(id);
}

void StrollSimulation::nextStreet(std::uint32_t id) {
    Person& p = people_[id];
    std::array<std::uint32_t, 4> around{};
    std::uint32_t count = 0;
    if (p.node == kNone) {
        const auto ends = streets_->ends(p.position);
        around = {ends[0], ends[1]};
        count = 2;
    } else {
        count = streets_->neighbors(p.node, around);
        const auto last = std::remove(around.begin(), around.begin() + count, p.from);
        if (last != around.begin()) count = static_cast<std::uint32_t>(last - around.begin());
    }
    p.from = p.node;
    p.node = around[below(rng::bits(seed_, id, tick_, steer::kNavBase + kTurn), count)];
    p.lane = {rng::uniform(-kLane, kLane, seed_, id, tick_, steer::kNavBase + kLaneX), rng::uniform(-kLane, kLane, seed_, id, tick_, steer::kNavBase + kLaneY)};
    begin(p, Walk::Street);
}

void StrollSimulation::ask(std::uint32_t id) {
    Person& p = people_[id];
    p.path.clear();
    p.waypoint = 0;
    if (how_ == Stroll::Fields) {
        begin(p, Walk::Field);
        return;
    }
    if (how_ == Stroll::Hops) {
        p.node = p.from = kNone;
        const Vec2 goal = goals_[p.place];
        if (!nav::clearLine(grid_, p.position, goal)) {
            float best = 1e30f;
            for (const std::uint32_t a : streets_->ends(p.position)) {
                const float hidden = nav::clearLine(grid_, p.position, streets_->center(a)) ? 0.0f : side_;
                for (const std::uint32_t b : streets_->ends(goal)) {
                    const float length = hidden + std::sqrt(lengthSquared(streets_->center(a) - p.position)) + std::sqrt(lengthSquared(streets_->center(b) - goal)) +
                                         static_cast<float>(nodeSteps_[std::size_t{b} * streets_->count() + a] * kStep) * city::kCellSize;
                    if (length >= best) continue;
                    best = length;
                    p.node = a;
                    p.lastNode = b;
                }
            }
            p.lane = {rng::uniform(-kLane, kLane, seed_, id, tick_, steer::kNavBase + kLaneX), rng::uniform(-kLane, kLane, seed_, id, tick_, steer::kNavBase + kLaneY)};
        }
        begin(p, Walk::Hop);
        return;
    }
    if (has(Stroll::Cache) && p.leader == kNone && fromCache(p)) {
        begin(p, Walk::Path);
        return;
    }
    ++stats_.requests;
    begin(p, Walk::Wait);
    p.waitingSince = tick_;
    queue_.push_back(id);
}

std::size_t StrollSimulation::cacheIndex(Vec2 from, std::uint32_t place) const {
    const std::uint32_t cell = grid_.cellAt(from);
    return (std::size_t{grid_.cellY(cell) / kSquare} * squares_ + grid_.cellX(cell) / kSquare) * places_.size() + place;
}

bool StrollSimulation::fromCache(Person& p) const {
    const Known entry = cache_[cacheIndex(p.position, p.place)];
    if (entry.path == kNone) return false;
    const std::vector<std::uint32_t>& stored = known_[entry.path];
    // Joined at the nearest cell in sight: far ahead, one push is enough to lose it behind a corner.
    float nearest = 1e30f;
    std::size_t join = 0;
    for (std::size_t k = entry.from, end = std::min<std::size_t>(stored.size(), entry.from + kJoinCells); k < end; ++k) {
        const float far = lengthSquared(grid_.center(stored[k]) - p.position);
        if (far > nearest || !nav::clearLine(grid_, p.position, grid_.center(stored[k]))) continue;
        nearest = far;
        join = k;
    }
    if (nearest == 1e30f) return false;
    p.path.assign(stored.begin() + entry.from, stored.end());
    p.waypoint = static_cast<std::uint32_t>(join - entry.from);
    return true;
}

void StrollSimulation::remember(const Person& p) {
    // The end of a shortest path is a shortest path too: it serves every square that it crosses. The first one found stays.
    const auto id = static_cast<std::uint32_t>(known_.size());
    bool useful = false;
    for (std::uint32_t k = 0; k < p.path.size(); ++k) {
        Known& entry = cache_[cacheIndex(grid_.center(p.path[k]), p.place)];
        if (entry.path != kNone) continue;
        entry = {id, k};
        useful = true;
    }
    if (useful) known_.push_back(p.path);
}

std::uint32_t StrollSimulation::goalCell(const Person& p) const { return p.leader != kNone ? grid_.cellAt(people_[p.leader].position) : places_[p.place]; }

void StrollSimulation::serve() {
    std::uint32_t left = budget_;
    while (left > 0) {
        if (active_ == kNone) {
            if (queue_.empty()) break;
            active_ = queue_.front();
            queue_.pop_front();
            search_.begin(grid_.cellAt(people_[active_].position), goalCell(people_[active_]));
        }
        std::uint64_t used = 0;
        const nav::AStar::Status status = search_.run(left, used);
        left -= static_cast<std::uint32_t>(std::min<std::uint64_t>(used, left));
        stats_.work += used;
        if (status == nav::AStar::Status::Running) break;
        Person& p = people_[active_];
        stats_.waits.push_back(tick_ - p.waitingSince);
        ++stats_.served;
        // The city is connected: there is always a path.
        search_.path(p.path);
        p.waypoint = p.path.size() > 1 ? 1 : 0;
        if (has(Stroll::Cache) && p.leader == kNone) remember(p);
        begin(p, Walk::Path);
        active_ = kNone;
    }
    stats_.queued = static_cast<std::uint32_t>(queue_.size() + (active_ == kNone ? 0 : 1));
}

bool StrollSimulation::followSomebody(std::uint32_t id) {
    Person& p = people_[id];
    const std::uint32_t x0 = neighbors_.cellCoord(p.position.x - kNearby), x1 = neighbors_.cellCoord(p.position.x + kNearby);
    const std::uint32_t y0 = neighbors_.cellCoord(p.position.y - kNearby), y1 = neighbors_.cellCoord(p.position.y + kNearby);
    std::uint32_t best = kNone;
    float nearest = kNearby * kNearby;
    for (std::uint32_t y = y0; y <= y1; ++y) {
        for (std::uint32_t x = x0; x <= x1; ++x) {
            for (const std::uint32_t other : neighbors_.cell(x, y)) {
                const Person& o = people_[other];
                // Only those who know where they go: so nobody can end up behind oneself.
                if (other == id || o.leader != kNone || o.walk != Walk::Path || lengthSquared(o.velocity) < 0.25f) continue;
                const float far = lengthSquared(o.position - p.position);
                if (far > nearest || (far == nearest && other > best) || !nav::clearLine(grid_, p.position, o.position)) continue;
                nearest = far;
                best = other;
            }
        }
    }
    if (best == kNone) return false;
    p.leader = best;
    p.until = tick_ + kTicksPerSecond * (20 + below(rng::bits(seed_, id, tick_, steer::kNavBase + kFollowFor), 41));
    p.lastSeen = people_[best].position;
    p.path.clear();
    begin(p, Walk::Behind);
    return true;
}

void StrollSimulation::endTrip(std::uint32_t id) {
    Person& p = people_[id];
    ++stats_.arrivals;
    const float straight = std::sqrt(lengthSquared(p.position - p.start));
    if (straight > 20.0f) detours_.push_back(p.walked / straight);
    if (has(Stroll::Followers) && (rng::bits(seed_, id, tick_, steer::kNavBase + kFollow) >> 63) != 0 && followSomebody(id)) return;
    nextTrip(id);
}

void StrollSimulation::giveUp(std::uint32_t id) {
    ++stats_.stuck;
    stats_.stuckCells.push_back(grid_.cellAt(people_[id].position));
    people_[id].node = kNone;
    nextTrip(id);
}

void StrollSimulation::checkProgress(std::uint32_t id) {
    Person& p = people_[id];
    if (p.walk == Walk::Wait || tick_ - p.checkTick < kProgressEvery) return;
    const bool still = lengthSquared(p.position - p.checkpoint) < kProgress * kProgress;
    p.checkTick = tick_;
    p.checkpoint = p.position;
    if (!still) return;
    if (p.leader == kNone) giveUp(id);
    // Somebody may stand behind a leader who stands.
    else if (lengthSquared(people_[p.leader].position - p.position) > kApart * kApart) p.lost = true;
}

void StrollSimulation::plan() {
    for (std::uint32_t id = 0; id < people_.size(); ++id) {
        Person& p = people_[id];
        checkProgress(id);
        if (p.rank > 0) {
            if (p.lost) ask(id); // a way to the first one of the group
        } else if (p.leader != kNone) {
            if (p.lost || tick_ >= p.until) nextTrip(id);
        } else if (p.arrived) {
            endTrip(id);
        } else if (p.crossed) {
            if (how_ == Stroll::Streets) {
                nextStreet(id);
            } else {
                p.from = p.node;
                p.node = nextOf(p);
                begin(p, Walk::Hop);
            }
        } else if (p.lost) {
            ++stats_.replans;
            ask(id);
        }
        p.arrived = p.crossed = p.lost = false;
    }
    serve();
}

std::uint32_t StrollSimulation::nextOf(const Person& p) const {
    return p.node == p.lastNode ? kNone : nextNode_[std::size_t{p.lastNode} * streets_->count() + p.node];
}

// --- walk(): every thread ---

Vec2 StrollSimulation::behind(Person& p) const {
    const Vec2 leader = positions_[p.leader], going = velocities_[p.leader], away = p.position - leader;
    const float speed = std::sqrt(lengthSquared(going));
    const Vec2 place = p.rank > 0 ? kPlaces[p.rank] : Vec2{0.0f, kFollowGap};
    if (nav::clearLine(grid_, p.position, leader)) {
        p.lastSeen = leader;
        // Behind somebody who stands: no place to keep, only a distance.
        if (speed < 0.3f) return lengthSquared(away) > 4.0f ? nav::walkTowards(p.position, leader, true) : Vec2{0.0f, 0.0f};
        const Vec2 ahead = going * (1.0f / speed), right{ahead.y, -ahead.x};
        Vec2 aim = leader + right * place.x - ahead * place.y;
        if (!nav::clearLine(grid_, p.position, aim)) aim = leader - ahead * place.y;
        return steer::truncate(going + (aim - p.position), steer::kMaxSpeed);
    }
    // Around the corner: where they were seen last, from where one should see them again.
    if (lengthSquared(p.lastSeen - p.position) < 0.25f) p.lost = true;
    return nav::walkTowards(p.position, p.lastSeen, false);
}

Vec2 StrollSimulation::desired(std::uint32_t id, Person& p) const {
    Vec2 want{0.0f, 0.0f};
    switch (p.walk) {
    case Walk::Wait: return want;
    case Walk::Behind: want = behind(p); break;
    case Walk::Path: {
        if (p.rank > 0 && lengthSquared(positions_[p.leader] - p.position) < kSeenAgain * kSeenAgain && nav::clearLine(grid_, p.position, positions_[p.leader])) {
            p.walk = Walk::Behind;
            return behind(p);
        }
        const Vec2 goal = p.leader != kNone ? grid_.center(p.path.back()) : goals_[p.place];
        const nav::PathTarget target = nav::followPath(grid_, p.path, p.waypoint, p.position, goal);
        p.lost = target.lost || (p.leader != kNone && lengthSquared(goal - p.position) < 1.0f);
        // Those who lost their group hurry.
        if (!p.lost) want = nav::walkTowards(p.position, target.point, target.last) * (p.rank > 0 ? 1.0f : kStrollSpeed / steer::kMaxSpeed);
        break;
    }
    case Walk::Field: {
        const std::uint8_t code = fields_[p.place].direction[grid_.cellAt(p.position)];
        if (code < 8) want = nav::directionVector(code) * kStrollSpeed;
        break;
    }
    case Walk::Street:
    case Walk::Hop: {
        Vec2 aim = p.node != kNone ? streets_->center(p.node) + p.lane : goals_[p.place];
        const bool hidden = p.walk == Walk::Hop && !nav::clearLine(grid_, p.position, aim);
        if (hidden && p.from != kNone) aim = streets_->center(p.from) + p.lane; // pushed behind the corner: back to the crossroads
        want = nav::walkTowards(p.position, aim, false) * (kStrollSpeed / steer::kMaxSpeed);
        const float far = lengthSquared(aim - p.position);
        p.crossed = p.node != kNone && far < kCrossing * kCrossing;
        // They know where they go next: the corner is cut as soon as it is in sight.
        if (hidden) {
            p.crossed = false;
            p.lost = p.from == kNone || !nav::clearLine(grid_, p.position, aim);
        } else if (p.walk == Walk::Hop && p.node != kNone && !p.crossed && far < kCut * kCut) {
            const std::uint32_t next = nextOf(p);
            p.crossed = nav::clearLine(grid_, p.position, next != kNone ? streets_->center(next) + p.lane : goals_[p.place]);
        }
        break;
    }
    }
    if (p.rank == 0 && p.groupSize > 1) {
        for (std::uint32_t other = id + 1; other < id + p.groupSize; ++other)
            if (lengthSquared(positions_[other] - p.position) > kApart * kApart) return want * 0.4f;
    }
    return want;
}

void StrollSimulation::walk() {
    const std::size_t n = people_.size();
    neighbors_.configure(side_, orca::kNeighborRadius * UniformGrid::kCellMargin);
    jobs_.run(tasksFor(n), [&](std::uint32_t task, std::uint32_t) {
        for (std::size_t id = std::size_t{task} * kPeoplePerTask, end = std::min(n, id + kPeoplePerTask); id < end; ++id) {
            const Person& p = people_[id];
            positions_[id] = p.position;
            velocities_[id] = p.velocity;
            cells_[id] = neighbors_.cellCoord(p.position.x) | neighbors_.cellCoord(p.position.y) << 16;
        }
    });
    neighbors_.buildFromCellsParallel(cells_, jobs_, [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            const std::uint32_t id = neighbors_.items()[i];
            sorted_[i] = {positions_[id], velocities_[id], id};
        }
    });
    struct Sorted {
        const std::vector<orca::Body>& bodies;
        Vec2 position(std::uint32_t j) const { return bodies[j].position; }
        Vec2 velocity(std::uint32_t j) const { return bodies[j].velocity; }
        std::uint32_t id(std::uint32_t j) const { return bodies[j].id; }
    };
    jobs_.run(tasksFor(n), [&](std::uint32_t task, std::uint32_t worker) {
        orca::AgentScratch& scratch = scratch_[worker];
        for (std::size_t i = std::size_t{task} * kPeoplePerTask, end = std::min(n, i + kPeoplePerTask); i < end; ++i) {
            const orca::Body body = sorted_[i];
            Person& p = people_[body.id];
            const Vec2 want = desired(body.id, p);
            orca::findBodies(body, Sorted{sorted_}, [&](auto&& f) {
                neighbors_.forEachNearbyRow(body.position, [&](std::uint32_t begin, std::uint32_t last) {
                    for (std::uint32_t j = begin; j < last; ++j) f(j);
                });
            }, scratch);
            Vec2 velocity = orca::turnTowards(body.velocity, orca::chooseVelocity(grid_, body, want, scratch));
            p.position = moveWithWalls(grid_, body.position, body.position + velocity * kDt, velocity);
            p.velocity = velocity;
            p.walked += std::sqrt(lengthSquared(p.position - body.position));
            p.arrived = p.leader == kNone && p.walk != Walk::Street && p.walk != Walk::Wait && lengthSquared(goals_[p.place] - p.position) < kPlace * kPlace;
        }
    });
    ++tick_;
}

void StrollSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(people_.size());
    for (std::uint32_t id = 0; id < people_.size(); ++id) out[id] = {id, people_[id].position, people_[id].velocity};
}

} // namespace throng
