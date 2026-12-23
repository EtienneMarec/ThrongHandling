#pragma once

#include "core/vec2.h"
#include "sim/village/village_sim.h"

#include <cstdint>
#include <span>
#include <vector>

// Track B3: what there is to talk about. Events, one a day for 20 inhabitants by default, drawn from the seed: each has a kind, a
// moment, and one or two people it happens to, picked among those who are in a fitting place at that moment. Events change nothing in the day of anybody:
// people only see them, and talk.

namespace throng::village {

enum class EventKind : std::uint8_t { None, Fight, Theft, Quarrel, Lost, Birth, Accident, Song };
inline constexpr std::uint32_t kEventKinds = 8;
// Fights and quarrels need two people at the same table.
constexpr bool needsTwo(EventKind kind) { return kind == EventKind::Fight || kind == EventKind::Quarrel; }
// What is worth telling first, and remembering longest: from 1 to 3.
constexpr std::uint32_t importance(EventKind kind) {
    switch (kind) {
    case EventKind::Birth:
    case EventKind::Fight: return 3;
    case EventKind::Theft:
    case EventKind::Accident:
    case EventKind::Quarrel: return 2;
    default: return 1;
    }
}

struct Event {
    EventKind kind = EventKind::None;
    Role place = Role::Square;
    std::uint8_t detail = 0; // what was lost, stolen, sung... from 0 to kDetails - 1; the words are in talk_book.cpp
    std::uint32_t tick = 0;
    std::uint32_t who = kNone, other = kNone; // other: fights and quarrels only
    Vec2 position;

    bool involves(std::uint32_t id) const { return id == who || id == other; }
};

inline constexpr std::uint32_t kDetails = 8;
// Another detail for the same kind of event; `random` chooses which. A baby is a girl or a boy.
constexpr std::uint8_t otherDetail(EventKind kind, std::uint8_t detail, std::uint64_t random) {
    return static_cast<std::uint8_t>(kind == EventKind::Birth ? detail ^ 1u : (detail + 1 + random % (kDetails - 1)) % kDetails);
}
inline constexpr std::uint32_t kPeoplePerEvent = 20; // one event a day for so many inhabitants
inline constexpr float kSightRadius = 10.0f; // m

inline bool awake(const VillageSimulation& v, std::uint32_t id) { return v.action(id) != Action::Sleep || v.walkers().onGround(id); }
// Everyone awake within kSightRadius of the event and without a wall in between, in ascending id.
void findWitnesses(const VillageSimulation& village, const Event& event, std::vector<std::uint32_t>& out);

// Who sits at every table and bench, kept up to date from the arrivals of each tick.
class Seats {
public:
    explicit Seats(const VillageSimulation& village);
    void update(); // after each step of the village
    // Object where this person sits with others, or could; kNone if they do something else.
    std::uint32_t seatOf(std::uint32_t id) const;
    // The people sitting at `object`, in no meaningful order but always the same one. `out` has room for kMostPlaces.
    std::uint32_t sitting(std::uint32_t object, std::uint32_t* out) const;

    static constexpr std::uint32_t kMostPlaces = kTablePlaces > kBenchPlaces ? kTablePlaces : kBenchPlaces;

private:
    void sit(std::uint32_t id);

    const VillageSimulation& village_;
    std::vector<std::uint32_t> places_; // [object * kMostPlaces + k]: someone who sat there, maybe gone since
};

class EventSource {
public:
    EventSource(const VillageSimulation& village, std::uint64_t seed, std::uint32_t perDay) : village_(village), seed_(seed), perDay_(perDay) {}
    // Adds what happens in the current tick to all().
    void update(const Seats& seats);
    const std::vector<Event>& all() const { return events_; }

private:
    struct Planned {
        std::uint32_t tick;   // when to try next
        std::uint32_t number; // since the start, over all days
        EventKind kind;
    };
    void planDay(std::uint32_t day);
    bool happen(const Planned& planned, const Seats& seats);

    const VillageSimulation& village_;
    std::uint64_t seed_;
    std::uint32_t perDay_;
    std::uint32_t days_ = 0;        // planned
    std::vector<Planned> planned_;  // still to come, in no order
    std::vector<Event> events_;
};

} // namespace throng::village
