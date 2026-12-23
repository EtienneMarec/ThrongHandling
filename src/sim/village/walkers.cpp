#include "sim/village/walkers.h"

#include "sim/city/lod.h"
#include "sim/common/steering.h"
#include "sim/nav/walls.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace throng::village {

namespace {

constexpr std::size_t kUpdateChunk = 64;
constexpr std::size_t kCountChunk = 1024;
constexpr float kAwayStep = kAwaySpeed * steer::kMaxSpeed * kDt; // m per tick

} // namespace

void Walkers::Bodies::resize(std::size_t n) {
    for (auto* v : {&px, &py, &vx, &vy}) v->assign(n, 0.0f);
    id.assign(n, 0);
    cell.assign(n, 0);
}

Walkers::Walkers(const Village& village, const RunOptions& options)
    : grid_(village.grid), lod_(options.lod), own_(options.threads > 1 && !options.jobs ? std::make_unique<JobSystem>(options.threads) : nullptr),
      jobs_(options.threads == 1 ? nullptr : options.jobs ? options.jobs : own_.get()), trips_(village, options.pathBudget, jobs_), workers_(options.threads) {
    const float side = static_cast<float>(grid_.width) * grid_.cellSize;
    camera_ = {side * 0.5f, side * 0.5f};
    neighbors_.configure(side, orca::kNeighborRadius);
    const std::size_t n = village.inhabitants.size();
    position_.resize(n);
    slot_.assign(n, kNone);
    squeezeUntil_.assign(n, 0);
    cur_.resize(n);
    sorted_.resize(n);
    afoot_.assign(n, 0);
    movedAt_.assign(n, 0);
    dueAt_.assign(n, kNone);
    if (options.away) setAway(true);
}

void Walkers::computeArrival(std::uint32_t id) {
    const float ticks = std::ceil(trips_.routeLength(id, position_[id]) / kAwayStep);
    movedAt_[id] = tick_;
    dueAt_[id] = tick_ + std::max(1u, static_cast<std::uint32_t>(ticks));
}

template <typename F>
void Walkers::forEveryone(F&& f) {
    const auto n = static_cast<std::uint32_t>(position_.size());
    constexpr std::uint32_t kChunk = 128;
    auto some = [&](std::uint32_t task, std::uint32_t) {
        for (std::uint32_t id = task * kChunk; id < std::min(n, (task + 1) * kChunk); ++id) f(id);
    };
    const std::uint32_t tasks = (n + kChunk - 1) / kChunk;
    if (jobs_) jobs_->run(tasks, some);
    else for (std::uint32_t task = 0; task < tasks; ++task) some(task, 0u);
}

void Walkers::catchUp(std::uint32_t id) {
    if (!away_ || dueAt_[id] == kNone || movedAt_[id] == tick_) return;
    position_[id] = trips_.along(id, position_[id], static_cast<float>(tick_ - movedAt_[id]) * kAwayStep);
    movedAt_[id] = tick_;
}

void Walkers::leaveWall(std::uint32_t id) {
    const Vec2 p = position_[id];
    const std::uint32_t cell = grid_.cellAt(p);
    if (grid_.walkable(cell)) return;
    const auto x = static_cast<std::int64_t>(grid_.cellX(cell)), y = static_cast<std::int64_t>(grid_.cellY(cell));
    float best = 1e30f;
    // The next ring could hold a closer one: a corner is farther than a side.
    for (std::int64_t ring = 1, last = grid_.width; ring <= last; ++ring) {
        for (std::int64_t cy = y - ring; cy <= y + ring; ++cy) {
            for (std::int64_t cx = x - ring; cx <= x + ring; ++cx) {
                if (std::max(std::abs(cx - x), std::abs(cy - y)) != ring || !grid_.walkable(cx, cy)) continue;
                const Vec2 center = grid_.center(grid_.index(static_cast<std::uint32_t>(cx), static_cast<std::uint32_t>(cy)));
                const float d = lengthSquared(center - p);
                if (d >= best) continue;
                best = d;
                position_[id] = center;
                last = std::min(last, ring + 1);
            }
        }
    }
}

void Walkers::setAway(bool away) {
    if (away == away_) return;
    if (away) {
        trips_.completeFields();
        awayCount_ = count_;
        count_ = 0;
        away_ = true;
        forEveryone([&](std::uint32_t id) {
            slot_[id] = kNone;
            if (trips_.target(id) == kNone) return;
            trips_.sendAway(id);
            computeArrival(id);
        });
        std::vector<Due> all;
        for (std::uint32_t id = 0; id < position_.size(); ++id)
            if (dueAt_[id] != kNone) all.push_back({dueAt_[id], id});
        due_ = {std::greater<>{}, std::move(all)};
        return;
    }
    const auto n = static_cast<std::uint32_t>(position_.size());
    forEveryone([&](std::uint32_t id) {
        catchUp(id);
        if (afoot_[id]) leaveWall(id);
    });
    away_ = false;
    due_ = {};
    for (std::uint32_t id = 0; id < n; ++id) {
        dueAt_[id] = kNone;
        if (!afoot_[id]) continue;
        putOnGround(id);
        if (trips_.target(id) != kNone) trips_.bringBack(id, position_[id], tick_);
    }
}

void Walkers::stepAway() {
    arrived_.clear();
    stuck_.clear();
    groundTicks_ += awayCount_;
    ++tick_;
    for (; !due_.empty() && due_.top().tick <= tick_; due_.pop()) { // of one tick, in ascending id
        const Due d = due_.top();
        if (dueAt_[d.id] != d.tick || (!arrived_.empty() && arrived_.back() == d.id)) continue;
        catchUp(d.id);
        dueAt_[d.id] = kNone;
        trips_.handle(d.id, TripEvent::Arrived, position_[d.id], tick_);
        arrived_.push_back(d.id);
    }
}

void Walkers::rest(std::uint32_t id, Vec2 position) {
    removeFromGround(id);
    trips_.stop(id);
    dueAt_[id] = kNone;
    position_[id] = position;
}

void Walkers::removeFromGround(std::uint32_t id) {
    if (away_) awayCount_ -= afoot_[id];
    afoot_[id] = 0;
    const std::uint32_t k = slot_[id];
    if (k == kNone) return;
    const std::uint32_t last = --count_;
    if (k != last) {
        for (auto* v : {&cur_.px, &cur_.py, &cur_.vx, &cur_.vy}) (*v)[k] = (*v)[last];
        cur_.id[k] = cur_.id[last];
        cur_.cell[k] = cur_.cell[last];
        slot_[cur_.id[k]] = k;
    }
    slot_[id] = kNone;
}

void Walkers::putOnGround(std::uint32_t id) {
    if (away_) awayCount_ += 1u - afoot_[id];
    afoot_[id] = 1;
    if (away_) return;
    if (slot_[id] != kNone) return;
    const Vec2 p = position_[id];
    const std::uint32_t k = count_++;
    slot_[id] = k;
    cur_.px[k] = p.x;
    cur_.py[k] = p.y;
    cur_.vx[k] = cur_.vy[k] = 0.0f;
    cur_.id[k] = id;
    cur_.cell[k] = packCell(p);
}

void Walkers::walkTo(std::uint32_t id, std::uint32_t object) {
    catchUp(id); // it may have been on its way to something else
    putOnGround(id);
    if (!away_) {
        trips_.start(id, position_[id], object, tick_);
        return;
    }
    leaveWall(id);
    trips_.departAway(id, position_[id], object, tick_);
    schedule(id);
}

void Walkers::stand(std::uint32_t id) {
    catchUp(id);
    putOnGround(id);
    trips_.stop(id);
    dueAt_[id] = kNone;
}

template <typename F>
void Walkers::inChunks(std::size_t chunk, F&& f) {
    const std::size_t n = count_;
    if (!jobs_) {
        f(std::size_t{0}, n, 0u);
        return;
    }
    jobs_->run(static_cast<std::uint32_t>((n + chunk - 1) / chunk), [&](std::uint32_t task, std::uint32_t worker) {
        const std::size_t begin = task * chunk;
        f(begin, std::min(n, begin + chunk), worker);
    });
}

void Walkers::step() {
    if (away_) {
        stepAway();
        return;
    }
    if (trips_.watchesCrowd(tick_)) {
        inChunks(kCountChunk, [&](std::size_t begin, std::size_t end, std::uint32_t) {
            for (std::size_t k = begin; k < end; ++k) trips_.countWalker(cur_.id[k], {cur_.px[k], cur_.py[k]});
        });
        trips_.endCount();
    }
    trips_.serve(position_, tick_);

    arrived_.clear();
    stuck_.clear();
    if (count_ > 0) {
        const std::span<const std::uint32_t> cells(cur_.cell.data(), count_);
        if (!jobs_) {
            neighbors_.buildFromCells(cells);
            gatherRange(0, count_);
        } else {
            neighbors_.buildFromCellsParallel(cells, *jobs_, [&](std::size_t begin, std::size_t end) { gatherRange(begin, end); });
        }
        inChunks(kUpdateChunk, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
            updateRange(begin, end, workers_[worker]);
        });
    }

    groundTicks_ += count_;
    ++tick_;
    events_.clear();
    for (Worker& w : workers_) {
        neighborTests_ += w.body.tested;
        w.body.tested = 0;
        squeezedTicks_ += w.squeezed;
        w.squeezed = 0;
        events_.insert(events_.end(), w.events.begin(), w.events.end());
        w.events.clear();
    }
    std::sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return a.id < b.id; }); // one each at most
    for (const Event& e : events_) {
        trips_.handle(e.id, e.kind, position_[e.id], tick_);
        if (e.kind == TripEvent::Arrived) arrived_.push_back(e.id);
        if (e.kind == TripEvent::Stuck) {
            stuck_.push_back(e.id);
            squeezeUntil_[e.id] = tick_ + kSqueezeTicks;
        }
    }
}

void Walkers::gatherRange(std::size_t begin, std::size_t end) {
    const std::uint32_t* order = neighbors_.items().data();
    const auto copy = [&](const auto& from, auto& to) {
        for (std::size_t k = begin; k < end; ++k) to[k] = from[order[k]];
    };
    copy(cur_.px, sorted_.px);
    copy(cur_.py, sorted_.py);
    copy(cur_.vx, sorted_.vx);
    copy(cur_.vy, sorted_.vy);
    copy(cur_.id, sorted_.id);
}

void Walkers::updateRange(std::size_t begin, std::size_t end, Worker& worker) {
    struct Slots {
        const Bodies& a;
        Vec2 position(std::uint32_t j) const { return {a.px[j], a.py[j]}; }
        Vec2 velocity(std::uint32_t j) const { return {a.vx[j], a.vy[j]}; }
        std::uint32_t id(std::uint32_t j) const { return a.id[j]; }
    };
    const Slots slots{sorted_};
    for (std::size_t i = begin; i < end; ++i) {
        const auto k = static_cast<std::uint32_t>(i);
        const orca::Body body{slots.position(k), slots.velocity(k), slots.id(k)};
        Vec2 velocity = body.velocity;
        bool lost = false;
        const lod::Level level = lod::levelAt(lod_, camera_, body.position);
        if (level.decides(tick_, body.id)) {
            const Vec2 desired = trips_.desiredVelocity(body.id, body.position, lost);
            if (level.abstract) {
                velocity = desired * lod::kAbstractSpeed;
            } else if (tick_ < squeezeUntil_[body.id]) {
                velocity = orca::turnTowards(velocity, desired, static_cast<float>(level.ticks) * kDt);
                worker.squeezed += level.ticks;
            } else {
                const float dt = static_cast<float>(level.ticks) * kDt;
                orca::findBodies(body, slots, [&](auto&& f) {
                    neighbors_.forEachNearbyRow(body.position, [&](std::uint32_t from, std::uint32_t to) {
                        for (std::uint32_t j = from; j < to; ++j) f(j);
                    });
                }, worker.body);
                velocity = orca::turnTowards(velocity, orca::chooseVelocity(grid_, body, desired, worker.body, dt), dt);
            }
        }
        const Vec2 p = moveWithWalls(grid_, body.position, body.position + velocity * kDt, velocity);
        cur_.px[k] = p.x;
        cur_.py[k] = p.y;
        cur_.vx[k] = velocity.x;
        cur_.vy[k] = velocity.y;
        cur_.id[k] = body.id;
        cur_.cell[k] = packCell(p);
        slot_[body.id] = k;
        position_[body.id] = p;
        const TripEvent event = lost ? TripEvent::Lost : trips_.check(body.id, p, tick_ + 1);
        if (event != TripEvent::None) worker.events.push_back({body.id, event});
    }
}

void Walkers::save(ByteWriter& w) const {
    w.all(tick_, away_, camera_.x, camera_.y);
    trips_.save(w, away_);
    for (std::uint32_t id = 0; id < position_.size(); ++id) {
        // Someone at rest may still be about to squeeze through, if they leave at once.
        const bool afoot = afoot_[id] != 0, squeezes = squeezeUntil_[id] > tick_, due = dueAt_[id] != kNone;
        w.all(position_[id].x, position_[id].y, static_cast<std::uint8_t>((afoot ? 1 : 0) | (squeezes ? 2 : 0) | (due ? 4 : 0)));
        if (squeezes) w.put(squeezeUntil_[id]);
        if (due) w.all(dueAt_[id], movedAt_[id]);
    }
    if (away_) return;
    // The ground, in its order: the next tick reads it.
    w.put(count_);
    for (std::uint32_t k = 0; k < count_; ++k) {
        const std::uint32_t id = cur_.id[k];
        w.all(id, cur_.vx[k], cur_.vy[k]);
    }
}

void Walkers::load(ByteReader& r) {
    r.all(tick_, away_, camera_.x, camera_.y);
    trips_.load(r, away_);
    std::vector<Due> all;
    awayCount_ = count_ = 0;
    for (std::uint32_t id = 0; id < position_.size(); ++id) {
        std::uint8_t flags = 0;
        r.all(position_[id].x, position_[id].y, flags);
        afoot_[id] = flags & 1;
        slot_[id] = dueAt_[id] = kNone;
        squeezeUntil_[id] = movedAt_[id] = 0;
        if (flags & 2) r.all(squeezeUntil_[id]);
        if (away_) awayCount_ += afoot_[id];
        if ((flags & 4) == 0) continue;
        r.all(dueAt_[id], movedAt_[id]);
        all.push_back({dueAt_[id], id});
    }
    due_ = {std::greater<>{}, std::move(all)};
    arrived_.clear();
    stuck_.clear();
    if (away_) return;
    count_ = r.get<std::uint32_t>();
    for (std::uint32_t k = 0; k < count_; ++k) {
        const auto id = r.get<std::uint32_t>();
        r.all(cur_.vx.at(k), cur_.vy[k]);
        cur_.id[k] = id;
        cur_.px[k] = position_[id].x;
        cur_.py[k] = position_[id].y;
        cur_.cell[k] = packCell(position_[id]);
        slot_[id] = k;
    }
}

} // namespace throng::village
