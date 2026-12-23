#include "sim/village/trips.h"

#include "sim/common/job_system.h"
#include "sim/common/steering.h"
#include "sim/nav/city.h"
#include "sim/nav/follow_path.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace throng::village {

namespace {

NavGrid largestRoom() {
    NavGrid g;
    g.reset(city::kBlock, city::kBlock, city::kCellSize);
    return g;
}

} // namespace

Trips::Trips(const Village& village, std::uint32_t budget, JobSystem* jobs)
    : village_(village), grid_(village.grid), budget_(budget), jobs_(jobs), trips_(village.inhabitants.size()),
      fields_(village.rooms.size()), crowd_(village.grid), searchGrid_(largestRoom()), search_(searchGrid_) {
    stats_.queued = static_cast<std::uint32_t>(fields_.size());
    jobsOfBatch_.resize(kBatch);
    for (FieldJob& job : jobsOfBatch_) job.builder = std::make_unique<nav::FlowFieldBuilder>(village.grid);
}

bool Trips::insideRoom(std::uint32_t room, std::uint32_t cell) const {
    return village_.rooms[room].contains(grid_.cellX(cell), grid_.cellY(cell));
}

std::uint32_t Trips::toSearch(const Room& r, std::uint32_t cell) const {
    return searchGrid_.index(grid_.cellX(cell) - r.x, grid_.cellY(cell) - r.y);
}

std::uint32_t Trips::toCity(const Room& r, std::uint32_t cell) const {
    return grid_.index(r.x + searchGrid_.cellX(cell), r.y + searchGrid_.cellY(cell));
}

void Trips::start(std::uint32_t id, Vec2 position, std::uint32_t object, std::uint32_t tick) {
    Trip& t = trips_[id];
    t.object = object;
    t.room = village_.objects[object].room;
    t.startedAt = t.checkTick = tick;
    t.from = t.checkpoint = position;
    if (insideRoom(t.room, grid_.cellAt(position))) askPath(id, tick);
    else t.stage = Stage::ToRoom;
}

void Trips::completeFields() {
    while (!allBuilt_) buildFields(budget_);
}

void Trips::departAway(std::uint32_t id, Vec2 position, std::uint32_t object, std::uint32_t tick) {
    Trip& t = trips_[id];
    t.object = object;
    t.room = village_.objects[object].room;
    t.startedAt = t.checkTick = tick;
    t.from = t.checkpoint = position;
    t.stage = Stage::ToRoom;
}

void Trips::bringBack(std::uint32_t id, Vec2 position, std::uint32_t tick) {
    Trip& t = trips_[id];
    t.checkTick = tick;
    t.checkpoint = position;
    if (insideRoom(t.room, grid_.cellAt(position))) askPath(id, tick);
}

Vec2 Trips::nextPoint(const Trip& t, Vec2 position, bool& last) const {
    const std::uint32_t cell = grid_.cellAt(position);
    last = insideRoom(t.room, cell);
    // A room is one open space, or almost (Walkers::leaveWall): straight to the object.
    if (last) return grid_.center(village_.objects[t.object].cell);
    return grid_.center(nav::stepCell(grid_, cell, fields_[t.room].direction[cell]));
}

float Trips::routeLength(std::uint32_t id, Vec2 position) const {
    const Trip& t = trips_[id];
    float meters = 0.0f;
    for (bool last = false; !last;) {
        const Vec2 next = nextPoint(t, position, last);
        meters += std::sqrt(lengthSquared(next - position));
        position = next;
    }
    return std::max(0.0f, meters - kReachRadius);
}

Vec2 Trips::along(std::uint32_t id, Vec2 position, float meters) const {
    const Trip& t = trips_[id];
    for (bool last = false; !last;) {
        const Vec2 next = nextPoint(t, position, last);
        const float whole = std::sqrt(lengthSquared(next - position)), reach = last ? std::max(0.0f, whole - kReachRadius) : whole;
        if (meters < reach || last) return whole > 0.0f ? position + (next - position) * (std::min(meters, reach) / whole) : position;
        meters -= reach;
        position = next;
    }
    return position;
}

void Trips::askPath(std::uint32_t id, std::uint32_t tick) {
    Trip& t = trips_[id];
    t.stage = Stage::Waiting;
    t.askedAt = tick;
    ++stats_.requests;
    queue_.push_back({id, ++t.request});
}

void Trips::countWalker(std::uint32_t id, Vec2 position) {
    const Trip& t = trips_[id];
    if (t.object == kNone || t.stage == Stage::Waiting) return;
    const std::uint32_t cell = grid_.cellAt(position);
    std::uint8_t code = nav::kUnreached;
    if (t.stage == Stage::ToRoom) {
        if (fields_[t.room].complete) code = fields_[t.room].direction[cell];
    } else {
        // Towards its waypoint, which may be several cells away.
        const auto sign = [](std::int64_t d) { return d > 0 ? 1 : d < 0 ? -1 : 0; };
        const std::uint32_t to = t.path[t.waypoint];
        const int dx = sign(std::int64_t{grid_.cellX(to)} - grid_.cellX(cell));
        const int dy = sign(std::int64_t{grid_.cellY(to)} - grid_.cellY(cell));
        const std::int64_t next = std::int64_t{cell} + dx + std::int64_t{dy} * grid_.width;
        if (next != cell) code = nav::directionCode(grid_, cell, static_cast<std::uint32_t>(next));
    }
    crowd_.addShared(cell, code);
}

void Trips::serve(std::span<const Vec2> positions, std::uint32_t tick) {
    if (!allBuilt_) {
        buildFields(budget_);
        return;
    }
    buildFields(std::max(1u, budget_ / 2));
    findPaths(positions, tick, std::max(1u, budget_ / 2));
    stats_.queued = static_cast<std::uint32_t>(queue_.size() + (active_.id == kNone ? 0 : 1));
}

void Trips::updateCrowd() {
    if (!jobs_) {
        crowd_.update();
        return;
    }
    constexpr std::size_t kChunk = 4096; // cells
    const std::size_t n = crowd_.cellCount();
    jobs_->run(static_cast<std::uint32_t>((n + kChunk - 1) / kChunk), [&](std::uint32_t task, std::uint32_t) {
        const std::size_t begin = task * kChunk;
        crowd_.updateCells(begin, std::min(n, begin + kChunk));
    });
    crowd_.endUpdate();
}

void Trips::beginFields() {
    if (allBuilt_) updateCrowd();
    for (std::uint32_t k = 0; k < kBatch; ++k) {
        FieldJob& job = jobsOfBatch_[k];
        job.running = firstRoom_ + k < fields_.size();
        if (!job.running) continue;
        const Room& r = village_.rooms[firstRoom_ + k];
        cells_.clear();
        for (std::uint32_t y = r.y; y < r.y + r.height; ++y)
            for (std::uint32_t x = r.x; x < r.x + r.width; ++x) cells_.push_back(grid_.index(x, y));
        job.builder->begin(job.next, cells_, allBuilt_ ? &crowd_ : nullptr);
    }
}

// First every field, without the crowd; then again in turn, for ever, with it. Walkers follow the old fields until the new
// ones are complete.
void Trips::buildFields(std::uint32_t budget) {
    if (!started_) {
        beginFields();
        started_ = true;
    }
    const std::uint32_t share = std::max(1u, budget / kBatch);
    auto work = [&](std::uint32_t k, std::uint32_t) {
        FieldJob& job = jobsOfBatch_[k];
        job.used = 0;
        if (job.running) job.running = job.builder->run(share, job.used) == nav::FlowFieldBuilder::Status::Running;
    };
    if (jobs_) jobs_->run(kBatch, work);
    else for (std::uint32_t k = 0; k < kBatch; ++k) work(k, 0);

    bool done = true;
    for (const FieldJob& job : jobsOfBatch_) {
        stats_.work += job.used;
        done = done && !job.running;
    }
    if (!done) return;
    started_ = false;
    for (std::uint32_t k = 0; k < kBatch && firstRoom_ + k < fields_.size(); ++k)
        std::swap(fields_[firstRoom_ + k], jobsOfBatch_[k].next);
    firstRoom_ += kBatch;
    if (firstRoom_ >= fields_.size()) {
        firstRoom_ = 0;
        allBuilt_ = true;
    }
}

bool Trips::beginSearch(std::span<const Vec2> positions) {
    while (!queue_.empty()) {
        active_ = queue_.front();
        queue_.pop_front();
        Trip& t = trips_[active_.id];
        if (t.object == kNone || t.stage != Stage::Waiting || t.request != active_.request) continue; // it has left since
        const std::uint32_t cell = grid_.cellAt(positions[active_.id]);
        if (!insideRoom(t.room, cell)) { // pushed out of the door while it waited
            t.stage = Stage::ToRoom;
            continue;
        }
        const Room& r = village_.rooms[t.room];
        for (std::uint32_t y = 0; y < searchGrid_.height; ++y) {
            for (std::uint32_t x = 0; x < searchGrid_.width; ++x) {
                const std::uint32_t c = searchGrid_.index(x, y);
                const bool inside = x < r.width && y < r.height;
                searchGrid_.blocked[c] = inside ? grid_.blocked[toCity(r, c)] : std::uint8_t{1};
                searchGrid_.extra[c] = inside ? grid_.extra[toCity(r, c)] : std::uint8_t{0};
            }
        }
        search_.begin(toSearch(r, cell), toSearch(r, village_.objects[t.object].cell));
        return true;
    }
    active_.id = kNone;
    return false;
}

void Trips::findPaths(std::span<const Vec2> positions, std::uint32_t tick, std::uint32_t budget) {
    std::uint32_t left = budget;
    while (left > 0) {
        if (active_.id == kNone && !beginSearch(positions)) return;
        std::uint64_t used = 0;
        const nav::AStar::Status status = search_.run(left, used);
        stats_.work += used;
        left -= static_cast<std::uint32_t>(used);
        if (status == nav::AStar::Status::Running) return; // it goes on next tick
        Trip& t = trips_[active_.id];
        if (t.object != kNone && t.stage == Stage::Waiting && t.request == active_.request) {
            // Inside a room there is always one.
            if (status != nav::AStar::Status::Found) throw std::logic_error("no path inside a room");
            search_.path(t.path);
            for (std::uint32_t& cell : t.path) cell = toCity(village_.rooms[t.room], cell);
            t.waypoint = t.path.size() > 1 ? 1 : 0;
            t.stage = Stage::Inside;
            t.checkTick = tick;
            t.checkpoint = positions[active_.id];
            ++stats_.served;
            stats_.waits.push_back(tick - t.askedAt);
        }
        active_.id = kNone;
    }
}

Vec2 Trips::desiredVelocity(std::uint32_t id, Vec2 position, bool& lost) {
    Trip& t = trips_[id];
    if (t.object == kNone || t.stage == Stage::Waiting) return {0.0f, 0.0f};
    if (t.stage == Stage::ToRoom) {
        const nav::FlowField& field = fields_[t.room];
        return field.complete ? nav::directionVector(field.direction[grid_.cellAt(position)]) * steer::kMaxSpeed : Vec2{};
    }
    const Vec2 goal = grid_.center(village_.objects[t.object].cell);
    const nav::PathTarget target = nav::followPath(grid_, t.path, t.waypoint, position, goal);
    lost = target.lost;
    return lost ? Vec2{} : nav::walkTowards(position, target.point, target.last);
}

TripEvent Trips::check(std::uint32_t id, Vec2 position, std::uint32_t tick) {
    Trip& t = trips_[id];
    if (t.object == kNone || t.stage == Stage::Waiting) return TripEvent::None;
    if (t.stage == Stage::ToRoom) {
        if (insideRoom(t.room, grid_.cellAt(position))) return TripEvent::Entered;
        if (!fields_[t.room].complete) t.checkTick = tick; // it has not been able to walk yet
    } else if (lengthSquared(grid_.center(village_.objects[t.object].cell) - position) < kReachRadius * kReachRadius) {
        return TripEvent::Arrived;
    }
    if (tick - t.checkTick < kProgressTicks) return TripEvent::None;
    const bool stuck = lengthSquared(position - t.checkpoint) < kMinProgress * kMinProgress;
    t.checkpoint = position;
    t.checkTick = tick;
    return stuck ? TripEvent::Stuck : TripEvent::None;
}

void Trips::handle(std::uint32_t id, TripEvent event, Vec2 position, std::uint32_t tick) {
    Trip& t = trips_[id];
    if (event == TripEvent::Entered) {
        askPath(id, tick);
    } else if (event == TripEvent::Lost) {
        ++stats_.replans;
        askPath(id, tick);
    } else if (event == TripEvent::Stuck) {
        ++stats_.stuck;
        stats_.stuckCells.push_back(grid_.cellAt(position));
        if (t.stage == Stage::Inside) askPath(id, tick);
    } else if (event == TripEvent::Arrived) {
        ++stats_.arrivals;
        stats_.trips.push_back({tick - t.startedAt, std::sqrt(lengthSquared(position - t.from))});
        t.object = kNone;
    }
}

// Searches that nobody waits for any more are left out of the queue: they cost nothing. The one under way is kept even then, as it
// goes on using the budget. Numbers of searches start again from 1.
void Trips::save(ByteWriter& w, bool away) const {
    const std::size_t before = w.size();
    w.all(firstRoom_, allBuilt_, started_);
    for (const nav::FlowField& f : fields_) f.save(w);
    if (started_) {
        for (std::uint32_t k = 0; k < kBatch && firstRoom_ + k < fields_.size(); ++k) {
            w.put(jobsOfBatch_[k].running);
            jobsOfBatch_[k].next.save(w);
            if (jobsOfBatch_[k].running) jobsOfBatch_[k].builder->save(w);
        }
    }
    crowd_.save(w);
    w.mapBytes += w.size() - before;

    for (const Trip& t : trips_) {
        w.put(t.object);
        if (t.object == kNone || away) continue;
        w.all(t.stage, t.checkTick, t.checkpoint.x, t.checkpoint.y);
        if (t.stage == Stage::Waiting) w.put(t.askedAt);
        if (t.stage == Stage::Inside) {
            w.put(t.waypoint);
            w.list(t.path);
        }
    }
    const auto awaited = [&](const Search& s) {
        const Trip& t = trips_[s.id];
        return t.object != kNone && t.stage == Stage::Waiting && t.request == s.request;
    };
    w.put(static_cast<std::uint32_t>(std::count_if(queue_.begin(), queue_.end(), awaited)));
    for (const Search& s : queue_)
        if (awaited(s)) w.put(s.id);
    w.put(active_.id);
    if (active_.id == kNone) return;
    w.put(awaited(active_));
    w.list(searchGrid_.blocked);
    w.list(searchGrid_.extra);
    search_.save(w);
}

void Trips::load(ByteReader& r, bool away) {
    r.all(firstRoom_, allBuilt_, started_);
    for (nav::FlowField& f : fields_) f.load(r);
    for (FieldJob& job : jobsOfBatch_) job.running = false;
    if (started_) {
        for (std::uint32_t k = 0; k < kBatch && firstRoom_ + k < fields_.size(); ++k) {
            FieldJob& job = jobsOfBatch_[k];
            job.running = r.get<bool>();
            job.next.load(r);
            if (job.running) job.builder->load(r, job.next, allBuilt_ ? &crowd_ : nullptr);
        }
    }
    crowd_.load(r);

    for (Trip& t : trips_) {
        t = {};
        t.object = r.get<std::uint32_t>();
        t.request = 1;
        if (t.object == kNone) continue;
        t.room = village_.objects.at(t.object).room;
        if (away) continue;
        r.all(t.stage, t.checkTick, t.checkpoint.x, t.checkpoint.y);
        if (t.stage == Stage::Waiting) r.all(t.askedAt);
        if (t.stage == Stage::Inside) {
            r.all(t.waypoint);
            r.list(t.path);
        }
    }
    queue_.clear();
    for (std::uint32_t left = r.get<std::uint32_t>(); left > 0; --left) queue_.push_back({r.get<std::uint32_t>(), 1});
    active_ = {r.get<std::uint32_t>(), 0};
    if (active_.id == kNone) return;
    active_.request = r.get<bool>() ? 1 : 0;
    r.list(searchGrid_.blocked);
    r.list(searchGrid_.extra);
    search_.load(r);
}

} // namespace throng::village
