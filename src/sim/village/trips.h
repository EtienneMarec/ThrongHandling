#pragma once

#include "sim/nav/astar.h"
#include "sim/nav/crowd_map.h"
#include "sim/nav/flow_field.h"
#include "sim/simulation.h"
#include "sim/village/village.h"

#include <deque>
#include <memory>
#include <span>
#include <vector>

// Walking to one of 10,000 objects. A flow field per object would not fit, so a trip has two stages:
//   1. to the room (or square) of the object, along a flow field shared by everyone who goes there; its destination is
//      every open cell of the room, so that each walker takes the nearest door. Fields are rebuilt in turn, a few at a time, with the cost
//      of the crowd, as in sim/city/route_service.h;
//   2. inside, along a path of its own to the object: an A* limited to the cells of the room.
// Fields lead to rooms and not to buildings: people who entered by the wrong side met others at the inner door, and two
// groups face to face in a door of 2 m never get through (docs/journal.md).
// Both share the budget of work per tick (RunOptions::pathBudget): half for the fields, half for the searches.
//
// Threads: desiredVelocity and check may run for different walkers at once, everything else on one thread, in an order
// that does not depend on the threads.

namespace throng::village {

inline constexpr float kReachRadius = 0.75f;         // m; an object is reached inside this distance of its middle
inline constexpr std::uint32_t kProgressTicks = 300; // a walker that has not moved 1 m in 5 s is stuck
inline constexpr float kMinProgress = 1.0f;          // m

enum class TripEvent : std::uint8_t { None, Entered, Lost, Arrived, Stuck };

class Trips {
public:
    // `jobs` may be null.
    Trips(const Village& village, std::uint32_t budget, JobSystem* jobs);

    // `id` leaves `position` for `object`, whatever it was doing.
    void start(std::uint32_t id, Vec2 position, std::uint32_t object, std::uint32_t tick);
    void stop(std::uint32_t id) { trips_[id].object = kNone; }

    // A village that nobody watches (Walkers::setAway): a trip is a length along the route, without any search.
    // Builds the fields that have never been built, all at once.
    void completeFields();
    void departAway(std::uint32_t id, Vec2 position, std::uint32_t object, std::uint32_t tick);
    // The walker of a trip under way: its search, if any, is void; and back, from `position`.
    void sendAway(std::uint32_t id) { trips_[id].stage = Stage::ToRoom; }
    void bringBack(std::uint32_t id, Vec2 position, std::uint32_t tick);
    // From `position` to where the object is reached: along the field of its room, then straight. Any thread.
    float routeLength(std::uint32_t id, Vec2 position) const;
    // Where a walker at `position` gets after `meters` of it. Any thread.
    Vec2 along(std::uint32_t id, Vec2 position, float meters) const;
    std::uint32_t target(std::uint32_t id) const { return trips_[id].object; } // object, or kNone

    bool watchesCrowd(std::uint32_t tick) const { return tick % kCrowdSampleTicks == 0; }
    // Before serve(), when watchesCrowd(): every walker once, from any thread, then endCount().
    void countWalker(std::uint32_t id, Vec2 position);
    void endCount() { crowd_.endSample(); }
    // One tick of path work. positions[id] is where everyone is.
    void serve(std::span<const Vec2> positions, std::uint32_t tick);

    // Velocity the walker wants; zero without a trip or while it waits for a path. Sets `lost` if it cannot see its path.
    Vec2 desiredVelocity(std::uint32_t id, Vec2 position, bool& lost);
    // What happened to the walker that has just moved to `position`, at the end of the tick before `tick`.
    TripEvent check(std::uint32_t id, Vec2 position, std::uint32_t tick);
    // Then, on one thread and in ascending id, for each of those that did not return None.
    void handle(std::uint32_t id, TripEvent event, Vec2 position, std::uint32_t tick);

    const NavStats& stats() const { return stats_; }

    // Everything but the statistics. `away`: no bodies, so no paths either.
    void save(ByteWriter& w, bool away) const;
    void load(ByteReader& r, bool away);
    std::uint32_t budget() const { return budget_; }

private:
    static constexpr std::uint32_t kCrowdSampleTicks = 15;

    enum class Stage : std::uint8_t { ToRoom, Waiting, Inside };
    // One cache line or two, so that threads working on different walkers never share one.
    struct alignas(64) Trip {
        std::uint32_t object = kNone;
        std::uint32_t room = 0;
        Stage stage = Stage::ToRoom;
        std::uint32_t waypoint = 0;
        std::uint32_t request = 0; // number of its last search: older ones in the queue are void
        std::uint32_t askedAt = 0; // tick
        std::uint32_t startedAt = 0;
        std::uint32_t checkTick = 0;
        Vec2 from, checkpoint;
        std::vector<std::uint32_t> path; // cells of the city
    };
    struct Search {
        std::uint32_t id, request;
    };

    bool insideRoom(std::uint32_t room, std::uint32_t cell) const;
    // The next corner of the route, and whether it is the object itself.
    Vec2 nextPoint(const Trip& t, Vec2 position, bool& last) const;
    std::uint32_t toSearch(const Room& r, std::uint32_t cell) const; // cell of the city -> cell of searchGrid_
    std::uint32_t toCity(const Room& r, std::uint32_t cell) const;
    void askPath(std::uint32_t id, std::uint32_t tick);
    void updateCrowd();
    void buildFields(std::uint32_t budget);
    void beginFields();
    void findPaths(std::span<const Vec2> positions, std::uint32_t tick, std::uint32_t budget);
    bool beginSearch(std::span<const Vec2> positions);

    const Village& village_;
    const NavGrid& grid_;
    std::uint32_t budget_;
    JobSystem* jobs_;
    std::vector<Trip> trips_; // by inhabitant
    NavStats stats_;

    std::vector<nav::FlowField> fields_; // by room
    nav::CrowdMap crowd_;
    // Fields are built kBatch at a time, each by a task of its own with its share of the budget: the number of tasks is
    // fixed, so the fields do not depend on the threads.
    static constexpr std::uint32_t kBatch = 8;
    struct FieldJob {
        std::unique_ptr<nav::FlowFieldBuilder> builder;
        nav::FlowField next;
        std::uint64_t used = 0;
        bool running = false;
    };
    std::vector<FieldJob> jobsOfBatch_;
    std::vector<std::uint32_t> cells_; // of the field being started
    std::uint32_t firstRoom_ = 0;      // of the batch
    bool allBuilt_ = false, started_ = false;

    std::deque<Search> queue_;
    Search active_{kNone, 0};
    NavGrid searchGrid_; // copy of the room being searched, walls around it
    nav::AStar search_;
};

} // namespace throng::village
