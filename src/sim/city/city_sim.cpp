#include "sim/city/city_sim.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/nav/city.h"

#include <algorithm>
#include <cmath>

namespace throng {

namespace {

// Streams, added to steer::kNavBase.
constexpr std::uint32_t kSpawnCell = 0;       // + attempt (< kSpawnAttempts): random cell, until a walkable one
constexpr std::uint32_t kSpawnAttempts = 64;
constexpr std::uint32_t kSpawnOffsetX = 100;  // position inside the cell
constexpr std::uint32_t kSpawnOffsetY = 101;
constexpr std::uint32_t kDestinationCell = 200; // + attempt, drawn with agent = destination index, tick 0
constexpr std::uint32_t kNextDestination = 300; // drawn at each (re)spawn and when a route is given up

constexpr float kWaypointRadius = 0.75f; // m; a waypoint counts as passed inside this distance
constexpr float kPlaceRadius = 4.0f;     // m; a destination is a place: reached anywhere inside this distance
constexpr float kLookAhead = 5.0f;          // m; farthest waypoint an agent aims at
constexpr std::uint32_t kResyncBack = 2;  // path cells looked at behind the waypoint when pushed off the path
constexpr std::uint32_t kResyncAhead = 6; // and ahead of it
constexpr float kKeepRight = 1.0f;       // share of the head-on separation turned to the right
constexpr std::uint32_t kProgressTicks = 300; // progress check period (5 s), counted from the route's start
constexpr float kMinProgress = 1.0f;          // m; less than this between two checks gives the route up

std::uint32_t uniformBelow(std::uint64_t bits, std::uint32_t n) {
    return static_cast<std::uint32_t>(((bits >> 32) * n) >> 32);
}

std::uint32_t randomWalkableCell(const NavGrid& g, std::uint64_t seed, std::uint32_t who, std::uint32_t stream,
                                 bool street = false) {
    const auto cells = static_cast<std::uint32_t>(g.blocked.size());
    for (std::uint32_t attempt = 0;; ++attempt) {
        const std::uint32_t c = uniformBelow(rng::bits(seed, who, attempt, steer::kNavBase + stream), cells);
        if (g.walkable(c) && (!street || city::isStreet(g.width, g.cellX(c), g.cellY(c)))) return c;
    }
}

} // namespace

CitySimulation::CitySimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method)
    : method_(method), side_(scenario.worldSide()), seed_(scenario.seed), budget_(options.pathBudget),
      grid_(city::generate(scenario.worldSide(), scenario.seed)) {
    // The grid covers whole cells, so the world is the grid.
    side_ = static_cast<float>(grid_.width) * grid_.cellSize;

    const std::uint32_t destinationCount = scenario.destinations == 0 ? 1 : scenario.destinations;
    destinations_.resize(destinationCount);
    for (std::uint32_t d = 0; d < destinationCount; ++d) {
        destinations_[d] = randomWalkableCell(grid_, seed_, d, kDestinationCell, true);
    }

    if (method_ == NavMethod::AStar) {
        search_ = std::make_unique<nav::AStar>(grid_);
    } else if (method_ == NavMethod::Hpa) {
        hpaGraph_ = std::make_unique<nav::HpaGraph>(grid_, kHpaCluster);
        hpa_ = std::make_unique<nav::HpaSearch>(*hpaGraph_);
        stats_.setupWork = hpaGraph_->buildWork();
    } else {
        fields_.resize(destinationCount);
        builder_ = std::make_unique<nav::FlowFieldBuilder>(grid_);
        builder_->begin(fields_[0], destinations_[0]);
        stats_.queued = destinationCount;
    }

    agents_.resize(scenario.agentCount);
    positions_.resize(scenario.agentCount);
    nextPosition_.resize(scenario.agentCount);
    nextVelocity_.resize(scenario.agentCount);
    for (std::uint32_t id = 0; id < scenario.agentCount; ++id) {
        Agent& a = agents_[id];
        a.position = spawnPosition(id, 0);
        a.velocity = {0.0f, 0.0f};
        a.destination = destinationCount; // none yet: chooseDestination draws any of them
        chooseDestination(id, 0);
        positions_[id] = a.position;
    }
}

Vec2 CitySimulation::spawnPosition(std::uint32_t id, std::uint32_t tick) const {
    const auto cells = static_cast<std::uint32_t>(grid_.blocked.size());
    std::uint32_t cell = 0;
    for (std::uint32_t attempt = 0; attempt < kSpawnAttempts; ++attempt) {
        cell = uniformBelow(rng::bits(seed_, id, tick, steer::kNavBase + kSpawnCell + attempt), cells);
        if (grid_.walkable(cell)) break;
    }
    while (!grid_.walkable(cell)) cell = (cell + 1) % cells; // (never reached in practice: 9 cells in 10 are open)
    const Vec2 corner = grid_.center(cell) - Vec2{0.5f, 0.5f} * grid_.cellSize;
    return corner + Vec2{rng::uniform(0.1f, 0.9f, seed_, id, tick, steer::kNavBase + kSpawnOffsetX),
                         rng::uniform(0.1f, 0.9f, seed_, id, tick, steer::kNavBase + kSpawnOffsetY)} *
                        grid_.cellSize;
}

void CitySimulation::chooseDestination(std::uint32_t id, std::uint32_t tick) {
    Agent& a = agents_[id];
    const auto n = static_cast<std::uint32_t>(destinations_.size());
    std::uint32_t d = uniformBelow(rng::bits(seed_, id, tick, steer::kNavBase + kNextDestination), n);
    if (d == a.destination) d = (d + 1) % n; // never the one it just reached (when there is another)
    a.destination = d;
    requestRoute(id, tick);
}

void CitySimulation::requestRoute(std::uint32_t id, std::uint32_t tick) {
    Agent& a = agents_[id];
    a.path.clear();
    a.waypoint = 0;
    ++stats_.requests;
    a.waitingSince = tick;
    if (method_ == NavMethod::Flow && fields_[a.destination].complete) {
        routeServed(a, tick);
        return;
    }
    if (method_ != NavMethod::Flow) queue_.push_back(id);
}

void CitySimulation::servePaths() {
    if (hpa_) servePathsWith(*hpa_);
    else servePathsWith(*search_);
}

template <typename Search>
void CitySimulation::servePathsWith(Search& search) {
    std::uint32_t left = budget_;
    while (left > 0) {
        if (active_ == kNotWaiting) {
            if (queue_.empty()) break;
            active_ = queue_.front();
            queue_.pop_front();
            const Agent& a = agents_[active_];
            search.begin(grid_.cellAt(a.position), destinations_[a.destination]);
        }
        std::uint64_t used = 0;
        const typename Search::Status status = search.run(left, used);
        left -= static_cast<std::uint32_t>(used);
        stats_.work += used;
        if (status == Search::Status::Running) break; // budget spent: the search goes on next tick
        Agent& a = agents_[active_];
        if (status == Search::Status::Found) {
            search.path(a.path);
            a.waypoint = a.path.size() > 1 ? 1 : 0;
            routeServed(a, tick_);
        } else {
            // No path: cannot happen in a connected city, but an agent must not wait forever. It asks again.
            queue_.push_back(active_);
        }
        active_ = kNotWaiting;
    }
    stats_.queued = static_cast<std::uint32_t>(queue_.size() + (active_ == kNotWaiting ? 0 : 1));
}

void CitySimulation::serveFlow() {
    std::uint32_t left = budget_;
    const auto n = static_cast<std::uint32_t>(fields_.size());
    while (left > 0 && building_ < n) {
        std::uint64_t used = 0;
        const nav::FlowFieldBuilder::Status status = builder_->run(left, used);
        left -= static_cast<std::uint32_t>(used);
        stats_.work += used;
        if (status == nav::FlowFieldBuilder::Status::Running) break;
        if (++building_ < n) builder_->begin(fields_[building_], destinations_[building_]);
    }
    stats_.queued = n - building_;
}

bool CitySimulation::clearLine(Vec2 from, Vec2 to) const {
    // Cells crossed by the segment, in order (Amanatides and Woo). Passing exactly through a corner counts as
    // crossing both cells beside it.
    const float size = grid_.cellSize;
    auto x = static_cast<std::int64_t>(std::floor(from.x / size)), y = static_cast<std::int64_t>(std::floor(from.y / size));
    const auto endX = static_cast<std::int64_t>(std::floor(to.x / size)), endY = static_cast<std::int64_t>(std::floor(to.y / size));
    if (!grid_.walkable(x, y)) return false;
    const Vec2 d = to - from;
    const std::int64_t stepX = d.x > 0.0f ? 1 : -1, stepY = d.y > 0.0f ? 1 : -1;
    const float inf = 1e30f;
    const float deltaX = d.x != 0.0f ? size / std::fabs(d.x) : inf, deltaY = d.y != 0.0f ? size / std::fabs(d.y) : inf;
    float nextX = d.x != 0.0f ? ((static_cast<float>(x + (stepX > 0 ? 1 : 0)) * size) - from.x) / d.x : inf;
    float nextY = d.y != 0.0f ? ((static_cast<float>(y + (stepY > 0 ? 1 : 0)) * size) - from.y) / d.y : inf;
    for (std::uint32_t guard = 0; (x != endX || y != endY) && guard < 64; ++guard) {
        if (nextX < nextY) {
            x += stepX;
            nextX += deltaX;
        } else if (nextY < nextX) {
            y += stepY;
            nextY += deltaY;
        } else {
            if (!grid_.walkable(x + stepX, y) || !grid_.walkable(x, y + stepY)) return false;
            x += stepX;
            y += stepY;
            nextX += deltaX;
            nextY += deltaY;
        }
        if (!grid_.walkable(x, y)) return false;
    }
    return x == endX && y == endY;
}

Vec2 CitySimulation::desiredVelocity(std::uint32_t id, Agent& a) {
    using namespace steer;
    const Vec2 goal = grid_.center(destinations_[a.destination]);
    Vec2 target = goal;
    bool last = true;
    if (method_ != NavMethod::Flow) {
        if (a.path.empty()) return {0.0f, 0.0f};
        // Next waypoint when the agent is near the current one, or already past it: closer to the following
        // waypoint than the current one is. The second test keeps an agent that misses a waypoint from circling it.
        while (a.waypoint + 1 < a.path.size()) {
            const Vec2 here = grid_.center(a.path[a.waypoint]), after = grid_.center(a.path[a.waypoint + 1]);
            if (!(lengthSquared(here - a.position) < kWaypointRadius * kWaypointRadius ||
                  lengthSquared(after - a.position) < lengthSquared(after - here))) {
                break;
            }
            ++a.waypoint;
        }
        // Pushed off the path (a wall between the agent and its waypoint): back to the farthest path cell in a window
        // around the waypoint that it sees, else a new route from here.
        if (!clearLine(a.position, grid_.center(a.path[a.waypoint]))) {
            const std::uint32_t lo = a.waypoint > kResyncBack ? a.waypoint - kResyncBack : 0;
            const std::uint32_t hi = std::min<std::uint32_t>(a.waypoint + kResyncAhead,
                                                             static_cast<std::uint32_t>(a.path.size()) - 1);
            bool found = false;
            for (std::uint32_t k = hi + 1; k-- > lo && !found;) {
                if (clearLine(a.position, grid_.center(a.path[k]))) {
                    a.waypoint = k;
                    found = true;
                }
            }
            if (!found) {
                ++stats_.replans;
                requestRoute(id, tick_);
                return {0.0f, 0.0f};
            }
        }
        // Smoothing: one waypoint further each tick while the next one is in sight and within kLookAhead.
        if (a.waypoint + 1 < a.path.size()) {
            const Vec2 next = grid_.center(a.path[a.waypoint + 1]);
            if (lengthSquared(next - a.position) < kLookAhead * kLookAhead && clearLine(a.position, next)) ++a.waypoint;
        }
        last = a.waypoint + 1 >= a.path.size();
        if (!last) target = grid_.center(a.path[a.waypoint]);
    } else {
        const nav::FlowField& field = fields_[a.destination];
        const std::uint8_t code = field.direction[grid_.cellAt(a.position)];
        if (code < 8) return nav::directionVector(code) * kMaxSpeed;
        if (code != nav::kArrived) return {0.0f, 0.0f};
    }
    // Arrive at the target: full speed, slowing down inside kSlowRadius of the final goal only.
    const Vec2 to = target - a.position;
    const float dist2 = lengthSquared(to);
    if (!(dist2 > 0.0f)) return {0.0f, 0.0f};
    const float dist = std::sqrt(dist2);
    const float speed = last && dist < kSlowRadius ? kMaxSpeed * (dist / kSlowRadius) : kMaxSpeed;
    return to * (speed / dist);
}

bool CitySimulation::open(Vec2 p) const {
    const float extent = static_cast<float>(grid_.width) * grid_.cellSize;
    if (!(p.x >= 0.0f && p.y >= 0.0f && p.x < extent && p.y < extent)) return false;
    return grid_.walkable(grid_.cellAt(p));
}

Vec2 CitySimulation::moveWithWalls(Vec2 p, Vec2 to, Vec2& velocity) const {
    if (open(to)) {
        // A diagonal move between two wall cells that touch at a corner would cross the corner: blocked.
        const std::uint32_t from = grid_.cellAt(p), dest = grid_.cellAt(to);
        const bool diagonal = grid_.cellX(from) != grid_.cellX(dest) && grid_.cellY(from) != grid_.cellY(dest);
        if (!diagonal || open({to.x, p.y}) || open({p.x, to.y})) return to;
    }
    if (open({to.x, p.y})) {
        velocity.y = 0.0f;
        return {to.x, p.y};
    }
    if (open({p.x, to.y})) {
        velocity.x = 0.0f;
        return {p.x, to.y};
    }
    velocity = {0.0f, 0.0f};
    return p;
}

void CitySimulation::step() {
    using namespace steer;
    const auto n = static_cast<std::uint32_t>(agents_.size());

    // Routes first, so a route found this tick is walked this tick.
    if (method_ != NavMethod::Flow) {
        servePaths();
    } else {
        serveFlow();
        for (std::uint32_t id = 0; id < n; ++id) {
            Agent& a = agents_[id];
            if (a.waitingSince != kNotWaiting && fields_[a.destination].complete) routeServed(a, tick_);
        }
    }

    neighbors_.build(positions_, side_, kNeighborRadius);
    std::uint64_t tested = 0;
    for (std::uint32_t id = 0; id < n; ++id) {
        Agent& a = agents_[id];
        const Vec2 self = a.position;
        terms_.clear();
        neighbors_.forEachNearbyCell(self, [&](std::span<const std::uint32_t> cell) {
            tested += cell.size();
            for (const std::uint32_t j : cell) {
                Vec2 term;
                if (separationTerm(self, positions_[j], term)) terms_.push_back({j, term});
            }
        });
        const Vec2 separation = sumInIdOrder(terms_);

        const Vec2 desired = a.waitingSince == kNotWaiting ? desiredVelocity(id, a) : Vec2{0.0f, 0.0f};
        Vec2 push = separation;
        // Keep right: the part of the separation that pushes straight back against the desired direction is turned
        // to the right of it, so two agents meeting head-on step aside instead of stopping face to face.
        const float desired2 = lengthSquared(desired);
        const float against = dot(push, desired);
        if (desired2 > 0.0f && against < 0.0f) {
            const Vec2 right{desired.y, -desired.x};
            push = push + right * (-against / desired2) * kKeepRight;
        }
        Vec2 force = (desired - a.velocity) * kWeightArrive + push * kWeightSeparation;
        force = truncate(force, kMaxForce);
        Vec2 velocity = truncate(a.velocity + force * kDt, kMaxSpeed);
        const Vec2 position = moveWithWalls(self, self + velocity * kDt, velocity);
        nextPosition_[id] = position;
        nextVelocity_[id] = velocity;
    }
    neighborTests_ += tested;

    ++tick_;
    for (std::uint32_t id = 0; id < n; ++id) {
        Agent& a = agents_[id];
        a.position = nextPosition_[id];
        a.velocity = nextVelocity_[id];
        positions_[id] = a.position;
        const Vec2 goal = grid_.center(destinations_[a.destination]);
        if (a.waitingSince != kNotWaiting) continue;
        if (lengthSquared(goal - a.position) < kPlaceRadius * kPlaceRadius) {
            // Arrived: the agent enters the place; another one comes into the city somewhere else (same id).
            ++stats_.arrivals;
            a.position = spawnPosition(id, tick_);
            a.velocity = {0.0f, 0.0f};
            positions_[id] = a.position;
            a.destination = static_cast<std::uint32_t>(destinations_.size()); // any destination may come next
            chooseDestination(id, tick_);
        } else if (tick_ - a.checkTick >= kProgressTicks) {
            if (lengthSquared(a.position - a.checkpoint) < kMinProgress * kMinProgress) {
                ++stats_.stuck;
                chooseDestination(id, tick_);
            } else {
                a.checkpoint = a.position;
                a.checkTick = tick_;
            }
        }
    }
}

void CitySimulation::routeServed(Agent& a, std::uint32_t tick) {
    stats_.waits.push_back(tick - a.waitingSince);
    ++stats_.served;
    a.waitingSince = kNotWaiting;
    a.checkpoint = a.position;
    a.checkTick = tick;
}

void CitySimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agents_.size());
    for (std::uint32_t id = 0; id < agents_.size(); ++id) {
        out[id] = {id, agents_[id].position, agents_[id].velocity};
    }
}

} // namespace throng
