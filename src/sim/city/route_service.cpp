#include "sim/city/route_service.h"

#include "core/rng.h"
#include "sim/common/job_system.h"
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
constexpr float kLookAhead = 5.0f;          // m; farthest waypoint an agent aims at
constexpr std::uint32_t kResyncBack = 2;  // path cells looked at behind the waypoint when pushed off the path
constexpr std::uint32_t kResyncAhead = 6; // and ahead of it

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

RouteService::RouteService(const NavGrid& grid, NavMethod method, std::uint32_t destinations, std::uint64_t seed,
                           std::uint32_t budget, bool crowdRoutes)
    : method_(method), seed_(seed), budget_(budget), grid_(grid) {
    const std::uint32_t destinationCount = destinations == 0 ? 1 : destinations;
    destinations_.resize(destinationCount);
    goals_.resize(destinationCount);
    for (std::uint32_t d = 0; d < destinationCount; ++d) {
        destinations_[d] = randomWalkableCell(grid_, seed_, d, kDestinationCell, true);
        goals_[d] = grid_.center(destinations_[d]);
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
        if (crowdRoutes) crowd_ = std::make_unique<nav::CrowdMap>(grid_);
    }

}

void RouteService::spawn(std::uint32_t id, Route& a, std::uint32_t tick) {
    a.position = spawnPosition(id, tick);
    a.destination = static_cast<std::uint32_t>(destinations_.size()); // none yet: any of them may be drawn
    chooseDestination(id, a, tick);
}

void RouteService::arrive(std::uint32_t id, Route& a, std::uint32_t tick) {
    ++stats_.arrivals;
    const TripStart& from = tripStart_[id];
    stats_.trips.push_back({tick - from.tick, std::sqrt(lengthSquared(goals_[a.destination] - from.position))});
    spawn(id, a, tick);
}

void RouteService::giveUp(std::uint32_t id, Route& a, std::uint32_t tick) {
    ++stats_.stuck;
    stats_.stuckCells.push_back(grid_.cellAt(a.position));
    chooseDestination(id, a, tick);
}

void RouteService::replan(std::uint32_t id, Route& a, std::uint32_t tick) {
    ++stats_.replans;
    request(id, a, tick);
}

Vec2 RouteService::spawnPosition(std::uint32_t id, std::uint32_t tick) const {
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

void RouteService::chooseDestination(std::uint32_t id, Route& a, std::uint32_t tick) {
    const auto n = static_cast<std::uint32_t>(destinations_.size());
    std::uint32_t d = uniformBelow(rng::bits(seed_, id, tick, steer::kNavBase + kNextDestination), n);
    if (d == a.destination) d = (d + 1) % n; // never the one it just reached (when there is another)
    a.destination = d;
    if (id >= tripStart_.size()) tripStart_.resize(id + 1);
    tripStart_[id] = {a.position, tick};
    request(id, a, tick);
}

void RouteService::request(std::uint32_t id, Route& a, std::uint32_t tick) {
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

void RouteService::serve(std::span<Route> routes, std::uint32_t tick) {
    if (method_ == NavMethod::Flow) serveFlow(routes, tick);
    else if (hpa_) servePathsWith(*hpa_, routes, tick);
    else servePathsWith(*search_, routes, tick);
}

template <typename Search>
void RouteService::servePathsWith(Search& search, std::span<Route> routes, std::uint32_t tick) {
    std::uint32_t left = budget_;
    while (left > 0) {
        if (active_ == kNobody) {
            if (queue_.empty()) break;
            active_ = queue_.front();
            queue_.pop_front();
            const Route& a = routes[active_];
            search.begin(grid_.cellAt(a.position), destinations_[a.destination]);
        }
        std::uint64_t used = 0;
        const typename Search::Status status = search.run(left, used);
        left -= static_cast<std::uint32_t>(used);
        stats_.work += used;
        if (status == Search::Status::Running) break; // budget spent: the search goes on next tick
        Route& a = routes[active_];
        if (status == Search::Status::Found) {
            search.path(a.path);
            a.waypoint = a.path.size() > 1 ? 1 : 0;
            routeServed(a, tick);
        } else {
            // No path: cannot happen in a connected city, but an agent must not wait forever. It asks again.
            queue_.push_back(active_);
        }
        active_ = kNobody;
    }
    stats_.queued = static_cast<std::uint32_t>(queue_.size() + (active_ == kNobody ? 0 : 1));
}

void RouteService::serveFlow(std::span<Route> routes, std::uint32_t tick) {
    if (crowd_ && building_ == fields_.size()) {
        rebuildFields();
        return;
    }
    const std::uint32_t before = building_;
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
    // An agent only waits for a field that is not complete, so there is nobody to serve until one is.
    if (building_ == before) return;
    for (Route& a : routes) {
        if (a.waiting() && fields_[a.destination].complete) routeServed(a, tick);
    }
}

void RouteService::updateCrowd() {
    if (!jobs_) {
        crowd_->update();
        return;
    }
    constexpr std::size_t kChunk = 4096; // cells
    const std::size_t n = crowd_->cellCount();
    jobs_->run(static_cast<std::uint32_t>((n + kChunk - 1) / kChunk), [&](std::uint32_t task, std::uint32_t) {
        const std::size_t begin = task * kChunk;
        crowd_->updateCells(begin, std::min(n, begin + kChunk));
    });
    crowd_->endUpdate();
}

void RouteService::rebuildFields() {
    if (!rebuildStarted_) {
        rebuildStarted_ = true;
        updateCrowd();
        builder_->begin(next_, destinations_[rebuilding_], crowd_.get());
    }
    std::uint64_t used = 0;
    const nav::FlowFieldBuilder::Status status = builder_->run(std::max(1u, budget_ / kRebuildShare), used);
    stats_.work += used;
    if (status == nav::FlowFieldBuilder::Status::Running) return;
    rebuildStarted_ = false;
    std::swap(fields_[rebuilding_], next_);
    rebuilding_ = (rebuilding_ + 1) % static_cast<std::uint32_t>(fields_.size());
}

void RouteService::routeServed(Route& a, std::uint32_t tick) {
    stats_.waits.push_back(tick - a.waitingSince);
    ++stats_.served;
    a.waitingSince = Route::kNotWaiting;
    a.checkpoint = a.position;
    a.checkTick = tick;
}

bool RouteService::clearLine(Vec2 from, Vec2 to) const {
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

Vec2 RouteService::desiredVelocity(Route& a, Vec2 position, bool& lost) const {
    using namespace steer;
    const Vec2 goal = goals_[a.destination];
    Vec2 target = goal;
    bool last = true;
    if (method_ != NavMethod::Flow) {
        if (a.path.empty()) return {0.0f, 0.0f};
        // Next waypoint when the agent is near the current one, or already past it: closer to the following
        // waypoint than the current one is. The second test keeps an agent that misses a waypoint from circling it.
        while (a.waypoint + 1 < a.path.size()) {
            const Vec2 here = grid_.center(a.path[a.waypoint]), after = grid_.center(a.path[a.waypoint + 1]);
            if (!(lengthSquared(here - position) < kWaypointRadius * kWaypointRadius ||
                  lengthSquared(after - position) < lengthSquared(after - here))) {
                break;
            }
            ++a.waypoint;
        }
        // Pushed off the path (a wall between the agent and its waypoint): back to the farthest path cell in a window
        // around the waypoint that it sees, else a new route from here.
        if (!clearLine(position, grid_.center(a.path[a.waypoint]))) {
            const std::uint32_t lo = a.waypoint > kResyncBack ? a.waypoint - kResyncBack : 0;
            const std::uint32_t hi = std::min<std::uint32_t>(a.waypoint + kResyncAhead,
                                                             static_cast<std::uint32_t>(a.path.size()) - 1);
            bool found = false;
            for (std::uint32_t k = hi + 1; k-- > lo && !found;) {
                if (clearLine(position, grid_.center(a.path[k]))) {
                    a.waypoint = k;
                    found = true;
                }
            }
            if (!found) {
                lost = true;
                return {0.0f, 0.0f};
            }
        }
        // Smoothing: one waypoint further each tick while the next one is in sight and within kLookAhead.
        if (a.waypoint + 1 < a.path.size()) {
            const Vec2 next = grid_.center(a.path[a.waypoint + 1]);
            if (lengthSquared(next - position) < kLookAhead * kLookAhead && clearLine(position, next)) ++a.waypoint;
        }
        last = a.waypoint + 1 >= a.path.size();
        if (!last) target = grid_.center(a.path[a.waypoint]);
    } else {
        const nav::FlowField& field = fields_[a.destination];
        const std::uint8_t code = field.direction[grid_.cellAt(position)];
        if (code < 8) return nav::directionVector(code) * kMaxSpeed;
        if (code != nav::kArrived) return {0.0f, 0.0f};
    }
    // Arrive at the target: full speed, slowing down inside kSlowRadius of the final goal only.
    const Vec2 to = target - position;
    const float dist2 = lengthSquared(to);
    if (!(dist2 > 0.0f)) return {0.0f, 0.0f};
    const float dist = std::sqrt(dist2);
    const float speed = last && dist < kSlowRadius ? kMaxSpeed * (dist / kSlowRadius) : kMaxSpeed;
    return to * (speed / dist);
}

} // namespace throng
