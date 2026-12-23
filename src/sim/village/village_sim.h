#pragma once

#include "sim/simulation.h"
#include "sim/village/mind.h"
#include "sim/village/reservations.h"
#include "sim/village/walkers.h"

#include <span>
#include <vector>

// Track B1: people who live a whole day. Everyone has four needs and working hours, decides every 30 ticks (in turn by id),
// or at once when they arrive, are refused a place or lose it, asks for a place, walks there and uses it.
//
// A tick:
//   1. decisions, in parallel: each one brings its own needs up to date, looks for places with room and asks for one;
//   2. places are given on one thread, in ascending id (sim/village/reservations.h);
//   3. everyone walks (sim/village/walkers.h);
//   4. arrivals and places lost, on one thread, in ascending id.
//
// The village starts at 4 in the morning, everyone in bed.

namespace throng::village {

inline constexpr std::uint32_t kTicksPerMinute = 120; // a minute of the village lasts 2 s, a day 48 minutes
inline constexpr std::uint32_t kStartMinute = 240;
inline constexpr std::uint32_t kDecisionTicks = 30;
inline constexpr std::uint32_t kPatienceTicks = 90 * kTicksPerMinute; // a place is kept this long for someone on the way

// What each inhabitant has done since the start of the count, in ticks unless said otherwise.
struct DayLog {
    std::uint32_t asleep = 0, working = 0, eating = 0, meeting = 0, washing = 0, walking = 0, idle = 0;
    std::uint32_t stuck = 0;          // part of walking
    std::uint32_t shift = 0;          // working hours seen
    std::uint32_t atWork = 0;         // part of them spent using the workplace
    std::uint32_t starving = 0, longestStarving = 0; // with a hunger of zero: now, and the longest time in a row
    std::uint32_t dropped = 0;        // actions given up without any cause from outside
    std::uint32_t refused = 0;        // times somebody else took the last place
};

constexpr std::string_view mindName(MindKind kind) {
    switch (kind) {
    case MindKind::Random: return "village-random";
    case MindKind::StateMachine: return "village-fsm";
    case MindKind::BehaviorTree: return "village-bt";
    case MindKind::Utility: return "village-utility";
    }
    return "";
}

class VillageSimulation final : public Simulation {
public:
    VillageSimulation(const ScenarioConfig& scenario, const RunOptions& options, MindKind mind);

    std::string_view name() const override { return mindName(mind_); }
    void step() override {
        stepMinds();
        stepBodies();
    }
    // The two halves of a tick, to be called in turn: decisions and reservations (1 and 2 above), then moves (3 and 4).
    void stepMinds();
    void stepBodies();
    std::uint32_t tick() const override { return walkers_.tick(); }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(people_.size()); }
    float worldSide() const override { return static_cast<float>(village_.grid.width) * village_.grid.cellSize; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return walkers_.neighborTests(); }
    const NavGrid* navGrid() const override { return &village_.grid; }
    const NavStats* navStats() const override { return &walkers_.stats(); }
    JobSystem* jobSystem() override { return &jobs_; }

    const Village& village() const { return village_; }
    const Walkers& walkers() const { return walkers_; }
    const Reservations& reservations() const { return reservations_; }
    std::uint32_t minuteOfDay() const { return minuteAt(tick()); }
    Action action(std::uint32_t id) const { return people_[id].action; }
    bool arrived(std::uint32_t id) const { return people_[id].arrived; } // where the action takes place
    // Track C1: nobody watches the village any more, or somebody does again. Between two ticks. Same needs, decisions and places;
    // only the bodies change (sim/village/walkers.h), and how often people decide. Away, a tick uses one thread, the caller's.
    void setAway(bool away) { walkers_.setAway(away); }
    bool away() const { return walkers_.away(); }
    void setCamera(Vec2 camera) { walkers_.setCamera(camera); } // of the levels of detail
    // Needs as of the last decision.
    const Needs& needs(std::uint32_t id) const { return people_[id].needs; }

    // Those who left the object they were using in the last tick, in ascending id. They may have reached another one in the same tick:
    // walkers().arrived() comes after.
    const std::vector<std::uint32_t>& departed() const { return departed_; }

    // Counts from now on; endCount() brings everyone's log up to the current tick.
    void startCount();
    void endCount();
    const DayLog& log(std::uint32_t id) const { return logs_[id]; }
    std::uint64_t decisions() const { return decisions_; }
    // What this person would decide on now, with needs as of its last decision. The candidates are written to `room`.
    Situation look(std::uint32_t id, std::span<Candidate, kMaxCandidates> room) const;

    // Positions, needs, actions and reservations: everything a decision depends on.
    std::uint64_t stateHash() const;

    // Track C2. Everything that the next ticks depend on, but neither what the seed gives back (the map, the working hours) nor the
    // statistics (logs, decisions, navStats). load() wants a village made with the same scenario and options, threads aside: the
    // same bytes from sign().
    void save(ByteWriter& w) const;
    void load(ByteReader& r);
    void sign(ByteWriter& w) const;

private:
    struct Person {
        Needs needs;
        std::uint32_t workStart = 0;
        std::uint32_t since = 0;   // tick up to which needs and log are current
        std::uint32_t usedSince = 0; // tick of the arrival
        Action action = Action::Idle;
        bool arrived = false;
    };
    // Rooms by distance, and the objects of each room by what they are for.
    struct Directory {
        std::vector<std::uint32_t> nearestRoom;          // by cell
        std::vector<std::uint32_t> roomsByDistance;      // [room * rooms + rank]
        // By kind of search (kSearches): objects[start[room] .. start[room + 1]) of a room.
        std::vector<std::uint32_t> start[3], objects[3];
    };

    static std::uint32_t minuteAt(std::uint32_t tick) { return (kStartMinute + tick / kTicksPerMinute) % kMinutesPerDay; }
    void buildDirectory();
    // Brings needs and log to `tick`; the person has done the same thing since the last time.
    void advance(std::uint32_t id, std::uint32_t tick);
    void think(std::uint32_t id, std::vector<Request>& ask);
    std::uint32_t findCandidates(std::uint32_t id, std::uint64_t random, Candidate* out) const;
    Action actionOf(std::uint32_t object) const;

    MindKind mind_;
    std::uint64_t seed_;
    std::uint32_t awayDecisionTicks_;
    Village village_;
    Walkers walkers_;
    JobSystem alone_{1};
    JobSystem& jobs_;
    Reservations reservations_;
    Directory directory_;
    std::vector<Person> people_;
    std::vector<DayLog> logs_;
    std::uint64_t decisions_ = 0;

    std::vector<std::uint32_t> urgent_, deciding_, refused_, lost_, departed_; // ids, ascending
    std::vector<std::vector<Request>> perTask_;
    std::vector<Request> requests_;
};

} // namespace throng::village
