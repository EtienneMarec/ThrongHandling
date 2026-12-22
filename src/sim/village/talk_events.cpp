#include "sim/village/talk_events.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/nav/follow_path.h"

#include <algorithm>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kEventMinute = 40, kEventKind = 41, kEventPerson = 42, kEventDetail = 48;

constexpr std::uint32_t kFirstEvent = 360, kLastEvent = 1380; // minutes of the day: 6:00 to 23:00
constexpr std::uint32_t kTries = 200;                         // people looked at before waiting for the next minute

// Out of 100 events, by kind: most of them are small.
constexpr std::uint32_t kShare[kEventKinds] = {0, 6, 8, 22, 20, 2, 17, 25};

EventKind drawKind(std::uint64_t random) {
    auto left = static_cast<std::uint32_t>(random % 100);
    std::uint32_t kind = 1;
    while (left >= kShare[kind]) left -= kShare[kind++];
    return static_cast<EventKind>(kind);
}

} // namespace

void findWitnesses(const VillageSimulation& village, const Event& event, std::vector<std::uint32_t>& out) {
    out.clear();
    for (std::uint32_t id = 0; id < village.agentCount(); ++id) {
        const Vec2 p = village.walkers().position(id);
        if (lengthSquared(p - event.position) <= kSightRadius * kSightRadius && awake(village, id) &&
            nav::clearLine(village.village().grid, p, event.position))
            out.push_back(id);
    }
}

Seats::Seats(const VillageSimulation& village) : village_(village), places_(village.village().objects.size() * kMostPlaces, kNone) {
    for (std::uint32_t id = 0; id < village.agentCount(); ++id) sit(id);
}

std::uint32_t Seats::seatOf(std::uint32_t id) const {
    const Holding& h = village_.reservations().holding(id);
    return h.inUse() && village_.action(id) == Action::Meet ? h.object : kNone;
}

void Seats::sit(std::uint32_t id) {
    const std::uint32_t object = seatOf(id);
    if (object == kNone) return;
    std::uint32_t* const place = &places_[std::size_t{object} * kMostPlaces];
    if (std::find(place, place + kMostPlaces, id) != place + kMostPlaces) return; // came back to it
    // There are never more people than places, so one entry is free or belongs to someone who has left.
    *std::find_if(place, place + kMostPlaces, [&](std::uint32_t who) { return who == kNone || seatOf(who) != object; }) = id;
}

void Seats::update() {
    for (const std::uint32_t id : village_.walkers().arrived()) sit(id);
}

std::uint32_t Seats::sitting(std::uint32_t object, std::uint32_t* out) const {
    std::uint32_t count = 0;
    for (std::uint32_t k = 0; k < kMostPlaces; ++k) {
        const std::uint32_t who = places_[std::size_t{object} * kMostPlaces + k];
        if (who != kNone && seatOf(who) == object) out[count++] = who;
    }
    return count;
}

void EventSource::planDay(std::uint32_t day) {
    for (std::uint32_t k = 0; k < perDay_; ++k) {
        const std::uint32_t number = day * perDay_ + k;
        const auto minute = static_cast<std::uint32_t>(
            kFirstEvent + rng::bits(seed_, number, 0, steer::kVillageBase + kEventMinute) % (kLastEvent - kFirstEvent));
        const auto kind = drawKind(rng::bits(seed_, number, 0, steer::kVillageBase + kEventKind));
        planned_.push_back({(day * kMinutesPerDay + minute - kStartMinute) * kTicksPerMinute, number, kind});
    }
}

bool EventSource::happen(const Planned& planned, const Seats& seats) {
    const Village& v = village_.village();
    for (std::uint32_t t = 0; t < kTries; ++t) {
        const std::uint64_t random = rng::bits(seed_, planned.number, village_.tick() + t, steer::kVillageBase + kEventPerson);
        const auto who = static_cast<std::uint32_t>(random % village_.agentCount());
        const Holding& held = village_.reservations().holding(who);
        if (!held.inUse() || !awake(village_, who)) continue;
        const Role place = v.buildings[v.objects[held.object].building].role;
        const bool seated = seats.seatOf(who) != kNone;
        bool fits = false;
        switch (planned.kind) {
        case EventKind::Fight: fits = place == Role::Tavern && seated; break;
        case EventKind::Theft: fits = place == Role::Workshop && village_.action(who) == Action::Work; break;
        case EventKind::Quarrel: fits = place != Role::Tavern && seated; break;
        case EventKind::Lost: fits = place == Role::Square; break;
        case EventKind::Birth: fits = place == Role::Home; break;
        case EventKind::Accident: fits = place == Role::Workshop && village_.action(who) == Action::Work; break;
        case EventKind::Song: fits = (place == Role::Tavern || place == Role::Square) && seated; break;
        case EventKind::None: break;
        }
        if (!fits) continue;
        const auto detail = static_cast<std::uint8_t>(rng::bits(seed_, planned.number, 0, steer::kVillageBase + kEventDetail) % kDetails);
        Event e{planned.kind, place, detail, village_.tick(), who, kNone, village_.walkers().position(who)};
        if (needsTwo(planned.kind)) {
            std::uint32_t there[Seats::kMostPlaces];
            const std::uint32_t count = seats.sitting(held.object, there);
            if (count < 2) continue;
            const auto self = static_cast<std::uint32_t>(std::find(there, there + count, who) - there);
            e.other = there[(self + 1 + (random >> 32) % (count - 1)) % count];
        }
        events_.push_back(e);
        return true;
    }
    return false;
}

void EventSource::update(const Seats& seats) {
    const std::uint32_t now = village_.tick();
    while (days_ * kMinutesPerDay * kTicksPerMinute <= now + kStartMinute * kTicksPerMinute) planDay(days_++);
    std::size_t kept = 0;
    for (std::size_t i = 0; i < planned_.size(); ++i) {
        Planned p = planned_[i];
        if (p.tick <= now) {
            if (happen(p, seats)) continue;
            p.tick = now + kTicksPerMinute;
        }
        planned_[kept++] = p;
    }
    planned_.resize(kept);
}

} // namespace throng::village
