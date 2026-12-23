#include "sim/village/village_sim.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kOffsetX = 20, kOffsetY = 21, kWorkStart = 30, kFirstHunger = 31, kFirstSleep = 32, kFirstSocial = 33,
                        kDecision = 34, kFirstClean = 35;

constexpr std::uint32_t kEarliestStart = 420, kStartSpread = 121; // work starts between 7:00 and 9:00

// Needs lost per minute of the village.
constexpr float kHungerLoss = 1.0f / 600.0f, kHungerLossAsleep = 1.0f / 1800.0f;
constexpr float kSleepLoss = 1.0f / 960.0f;
constexpr float kSocialLoss = 1.0f / 1440.0f;
constexpr float kCleanLoss = 1.0f / 1440.0f;

// What people look for around them, and how many candidates at most.
struct Search {
    Need need;
    Action action;
    std::uint32_t most;
};
constexpr Search kSearches[] = {{Need::Hunger, Action::Eat, 5}, {Need::Social, Action::Meet, 5}, {Need::Wash, Action::Wash, 4}};
static_assert(2 + kSearches[0].most + kSearches[1].most + kSearches[2].most <= kMaxCandidates); // with a bed and a workplace
constexpr std::uint32_t kPerRoom = 3;  // of them in one room at most: several rooms to choose from
constexpr float kDetour = 1.4f;        // length of a trip over the straight line, about
constexpr float kMetersPerMinute = steer::kMaxSpeed * static_cast<float>(kTicksPerMinute) * kDt;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

} // namespace

VillageSimulation::VillageSimulation(const ScenarioConfig& scenario, const RunOptions& options, MindKind mind)
    : mind_(mind), seed_(scenario.seed), awayDecisionTicks_(options.awayDecisionTicks), village_(generate(scenario.worldSide(), scenario.agentCount, scenario.seed)),
      walkers_(village_, options), jobs_(walkers_.jobs() ? *walkers_.jobs() : alone_),
      reservations_(village_.objects, scenario.agentCount), people_(scenario.agentCount), logs_(scenario.agentCount) {
    buildDirectory();
    const auto draw = [&](std::uint32_t id, std::uint32_t stream, float lo, float hi) {
        return rng::uniform(lo, hi, seed_, id, 0, steer::kVillageBase + stream);
    };
    std::vector<Request> beds;
    for (std::uint32_t id = 0; id < agentCount(); ++id) {
        const std::uint32_t bed = village_.inhabitants[id].bed;
        beds.push_back({id, bed});
        const Vec2 offset{draw(id, kOffsetX, -0.4f, 0.4f), draw(id, kOffsetY, -0.4f, 0.4f)};
        walkers_.rest(id, village_.grid.center(village_.objects[bed].cell) + offset * village_.grid.cellSize);
        Person& p = people_[id];
        p.workStart = kEarliestStart + (scenario.sameHours ? kStartSpread / 2
                                                           : static_cast<std::uint32_t>(draw(id, kWorkStart, 0.0f, static_cast<float>(kStartSpread))));
        // In bed since 10 h before work, about.
        p.needs = {draw(id, kFirstHunger, 0.4f, 0.8f), draw(id, kFirstSleep, 0.6f, 0.8f), draw(id, kFirstSocial, 0.3f, 0.9f),
                   draw(id, kFirstClean, 0.3f, 0.9f)};
        p.action = Action::Sleep;
        p.arrived = true;
    }
    reservations_.grant(beds, 1, refused_);
    for (std::uint32_t id = 0; id < agentCount(); ++id) reservations_.arrive(id);
}

Action VillageSimulation::actionOf(std::uint32_t object) const {
    switch (offer(village_.objects[object].kind).need) {
    case Need::Hunger: return Action::Eat;
    case Need::Sleep: return Action::Sleep;
    case Need::Social: return Action::Meet;
    case Need::Work: return Action::Work;
    case Need::Wash: return Action::Wash;
    }
    return Action::Idle;
}

void VillageSimulation::buildDirectory() {
    const std::vector<Room>& rooms = village_.rooms;
    const auto n = static_cast<std::uint32_t>(rooms.size());
    const auto middle = [&](std::uint32_t r) {
        return Vec2{static_cast<float>(2 * rooms[r].x + rooms[r].width), static_cast<float>(2 * rooms[r].y + rooms[r].height)} * 0.5f;
    };
    const NavGrid& g = village_.grid;
    directory_.nearestRoom.resize(g.blocked.size());
    for (std::uint32_t cell = 0; cell < g.blocked.size(); ++cell) {
        std::uint32_t best = 0;
        float bestDistance = 1e30f;
        for (std::uint32_t r = 0; r < n; ++r) {
            const float d = rooms[r].contains(g.cellX(cell), g.cellY(cell)) ? -1.0f : lengthSquared(middle(r) * g.cellSize - g.center(cell));
            if (d < bestDistance) {
                bestDistance = d;
                best = r;
            }
        }
        directory_.nearestRoom[cell] = best;
    }
    for (std::uint32_t r = 0; r < n; ++r) {
        std::vector<std::uint32_t> order(n);
        for (std::uint32_t k = 0; k < n; ++k) order[k] = k;
        std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
            const float da = lengthSquared(middle(a) - middle(r)), db = lengthSquared(middle(b) - middle(r));
            return da != db ? da < db : a < b;
        });
        directory_.roomsByDistance.insert(directory_.roomsByDistance.end(), order.begin(), order.end());
    }
    for (std::uint32_t k = 0; k < std::size(kSearches); ++k) {
        for (std::uint32_t r = 0; r < n; ++r) {
            directory_.start[k].push_back(static_cast<std::uint32_t>(directory_.objects[k].size()));
            for (std::uint32_t o = 0; o < village_.objects.size(); ++o)
                if (village_.objects[o].room == r && actionOf(o) == kSearches[k].action) directory_.objects[k].push_back(o);
        }
        directory_.start[k].push_back(static_cast<std::uint32_t>(directory_.objects[k].size()));
    }
}

void VillageSimulation::advance(std::uint32_t id, std::uint32_t tick) {
    Person& p = people_[id];
    DayLog& log = logs_[id];
    const std::uint32_t ticks = tick - p.since;
    if (ticks == 0) return;
    const bool uses = p.arrived;
    const float minutes = static_cast<float>(ticks) / static_cast<float>(kTicksPerMinute);
    const float gain = uses ? offer(village_.objects[reservations_.holding(id).object].kind).gainPerMinute * minutes : 0.0f;
    const bool asleep = uses && p.action == Action::Sleep;
    Needs& n = p.needs;
    n.hunger = unit(n.hunger + (uses && p.action == Action::Eat ? gain : -(asleep ? kHungerLossAsleep : kHungerLoss) * minutes));
    n.sleep = unit(n.sleep + (asleep ? gain : -kSleepLoss * minutes));
    n.social = unit(n.social + (uses && p.action == Action::Meet ? gain : -kSocialLoss * minutes));
    n.clean = unit(n.clean + (uses && p.action == Action::Wash ? gain : -kCleanLoss * minutes));

    const bool shift = onShift(minuteAt(p.since), p.workStart);
    if (shift) log.shift += ticks;
    if (uses) {
        switch (p.action) {
        case Action::Sleep: log.asleep += ticks; break;
        case Action::Work:
            log.working += ticks;
            if (shift) log.atWork += ticks;
            break;
        case Action::Eat: log.eating += ticks; break;
        case Action::Meet: log.meeting += ticks; break;
        case Action::Wash: log.washing += ticks; break;
        case Action::Idle: break;
        }
    } else if (p.action != Action::Idle) {
        log.walking += ticks;
    } else {
        log.idle += ticks;
    }
    log.starving = n.hunger > 0.0f ? 0 : log.starving + ticks;
    log.longestStarving = std::max(log.longestStarving, log.starving);
    p.since = tick;
}

std::uint32_t VillageSimulation::findCandidates(std::uint32_t id, std::uint64_t random, Candidate* out) const {
    const NavGrid& g = village_.grid;
    const Vec2 here = walkers_.position(id);
    std::uint32_t count = 0;
    const auto add = [&](std::uint32_t object, Action action) {
        const float meters = std::sqrt(lengthSquared(g.center(village_.objects[object].cell) - here)) * kDetour;
        out[count++] = {object, action, meters / kMetersPerMinute, offer(village_.objects[object].kind).gainPerMinute};
    };
    // One's own bed and workplace always have room.
    add(village_.inhabitants[id].bed, Action::Sleep);
    add(village_.inhabitants[id].workplace, Action::Work);
    const auto rooms = static_cast<std::uint32_t>(village_.rooms.size());
    const std::uint32_t* order = &directory_.roomsByDistance[std::size_t{directory_.nearestRoom[g.cellAt(here)]} * rooms];
    for (std::uint32_t k = 0; k < std::size(kSearches); ++k) {
        const Search& search = kSearches[k];
        std::uint32_t found = 0;
        for (std::uint32_t rank = 0; rank < rooms && found < search.most; ++rank) {
            const std::uint32_t begin = directory_.start[k][order[rank]], size = directory_.start[k][order[rank] + 1] - begin;
            // In the evening every seat is taken: full rooms must cost nothing.
            if (reservations_.openInRoom(order[rank], search.need) == 0) continue;
            // From a random object, so that people do not all ask for the same one.
            const auto first = static_cast<std::uint32_t>((random & 0xFFFFFFFFu) * size >> 32);
            std::uint32_t inRoom = 0;
            for (std::uint32_t i = 0; i < size && inRoom < kPerRoom && found < search.most; ++i) {
                const std::uint32_t object = directory_.objects[k][begin + (first + i) % size];
                if (!reservations_.hasRoom(object)) continue;
                add(object, search.action);
                ++inRoom;
                ++found;
            }
        }
    }
    return count;
}

Situation VillageSimulation::look(std::uint32_t id, std::span<Candidate, kMaxCandidates> room) const {
    const Person& p = people_[id];
    Situation s;
    s.random = rng::bits(seed_, id, tick(), steer::kVillageBase + kDecision);
    s.candidates = {room.data(), findCandidates(id, s.random, room.data())};
    s.needs = p.needs;
    s.minute = minuteOfDay();
    s.workStart = p.workStart;
    s.action = p.action;
    s.object = reservations_.holding(id).object;
    s.arrived = p.arrived;
    s.usedMinutes = p.arrived ? (tick() - p.usedSince) / kTicksPerMinute : 0;
    return s;
}

void VillageSimulation::think(std::uint32_t id, std::vector<Request>& ask) {
    advance(id, tick());
    walkers_.catchUp(id);
    Candidate candidates[kMaxCandidates];
    const Situation s = look(id, candidates);
    const Choice c = decide(mind_, s);
    if (c.object != s.object) ask.push_back({id, c.object});
}

void VillageSimulation::stepMinds() {
    const std::uint32_t now = tick();
    // Ids whose turn it is, and the urgent ones.
    deciding_.clear();
    const std::uint32_t every = away() ? awayDecisionTicks_ : kDecisionTicks;
    const std::uint32_t first = (every - now % every) % every;
    std::size_t u = 0;
    for (std::uint32_t id = first; id < agentCount(); id += every) {
        for (; u < urgent_.size() && urgent_[u] < id; ++u) deciding_.push_back(urgent_[u]);
        if (u < urgent_.size() && urgent_[u] == id) ++u;
        deciding_.push_back(id);
    }
    deciding_.insert(deciding_.end(), urgent_.begin() + static_cast<std::ptrdiff_t>(u), urgent_.end());
    urgent_.clear();
    decisions_ += deciding_.size();

    gatherRequests(away() ? alone_ : jobs_, static_cast<std::uint32_t>(deciding_.size()), perTask_, requests_,
                   [&](std::uint32_t k, std::vector<Request>& ask) { think(deciding_[k], ask); });
    refused_.clear();
    departed_.clear();
    reservations_.grant(requests_, now + kPatienceTicks, refused_);
    std::size_t r = 0;
    for (const Request& q : requests_) {
        Person& p = people_[q.inhabitant];
        if (r < refused_.size() && refused_[r] == q.inhabitant) { // decides again at its next turn
            ++r;
            ++logs_[q.inhabitant].refused;
            continue;
        }
        const Action next = q.object == kNone ? Action::Idle : actionOf(q.object);
        // Given up before the end: on the way, or before the need was served. Going to work on time is not a whim.
        const bool served = p.action == Action::Sleep ? p.needs.sleep >= 0.9f
                            : p.action == Action::Eat ? p.needs.hunger >= 0.9f
                            : p.action == Action::Wash ? p.needs.clean >= 0.9f
                            : p.action == Action::Meet ? p.needs.social >= 0.9f || now - p.usedSince >= 30 * kTicksPerMinute
                                                       : !onShift(minuteAt(now), p.workStart);
        if (p.action != Action::Idle && next != Action::Work && !(p.arrived && served)) ++logs_[q.inhabitant].dropped;
        if (p.arrived) departed_.push_back(q.inhabitant);
        p.action = next;
        p.arrived = false;
        if (q.object == kNone) walkers_.stand(q.inhabitant);
        else walkers_.walkTo(q.inhabitant, q.object);
    }
}

void VillageSimulation::stepBodies() {
    walkers_.step();
    const std::uint32_t after = tick();
    for (const std::uint32_t id : walkers_.stuck()) logs_[id].stuck += kProgressTicks;
    lost_.clear();
    for (const std::uint32_t id : walkers_.arrived()) {
        advance(id, after);
        reservations_.arrive(id);
        people_[id].arrived = true;
        people_[id].usedSince = after;
        walkers_.rest(id);
    }
    reservations_.expire(after, lost_);
    for (const std::uint32_t id : lost_) {
        advance(id, after);
        people_[id].action = Action::Idle;
        walkers_.stand(id);
    }
    urgent_ = lost_;
}

void VillageSimulation::startCount() {
    endCount();
    std::fill(logs_.begin(), logs_.end(), DayLog{});
}

void VillageSimulation::endCount() {
    for (std::uint32_t id = 0; id < agentCount(); ++id) advance(id, tick());
}

void VillageSimulation::snapshot(std::vector<AgentSnapshot>& out) const {
    out.resize(agentCount());
    for (std::uint32_t id = 0; id < agentCount(); ++id) out[id] = {id, walkers_.position(id), walkers_.velocity(id)};
}

std::uint64_t VillageSimulation::stateHash() const {
    Fnv1a64 h;
    for (std::uint32_t id = 0; id < agentCount(); ++id) {
        const Person& p = people_[id];
        const Vec2 position = walkers_.position(id), velocity = walkers_.velocity(id);
        for (const float v : {position.x, position.y, velocity.x, velocity.y, p.needs.hunger, p.needs.sleep, p.needs.social,
                              p.needs.clean})
            h.f32(v);
        h.byte(static_cast<std::uint8_t>(p.action));
        h.byte(p.arrived);
    }
    reservations_.hash(h);
    return h.value();
}

void VillageSimulation::sign(ByteWriter& w) const {
    std::uint32_t hours = 0;
    for (std::uint32_t id = 0; id < agentCount(); ++id) hours = hours * 31 + people_[id].workStart;
    w.all(seed_, agentCount(), village_.grid.width, static_cast<std::uint32_t>(village_.objects.size()), hours, mind_, awayDecisionTicks_);
    walkers_.sign(w);
}

void VillageSimulation::save(ByteWriter& w) const {
    walkers_.save(w);
    reservations_.save(w);
    for (const Person& p : people_) w.all(p.needs.hunger, p.needs.sleep, p.needs.social, p.needs.clean, p.since, p.usedSince, p.action, p.arrived);
    w.list(urgent_);
}

void VillageSimulation::load(ByteReader& r) {
    walkers_.load(r);
    reservations_.load(r);
    for (Person& p : people_) r.all(p.needs.hunger, p.needs.sleep, p.needs.social, p.needs.clean, p.since, p.usedSince, p.action, p.arrived);
    r.list(urgent_);
    departed_.clear();
    std::fill(logs_.begin(), logs_.end(), DayLog{});
}

} // namespace throng::village
