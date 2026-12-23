#pragma once

#include "sim/avoid/orca_agent.h"
#include "sim/common/job_system.h"
#include "sim/common/uniform_grid.h"
#include "sim/village/trips.h"

#include <functional>
#include <memory>
#include <queue>
#include <vector>

// The people of the village as bodies: those who walk or stand avoid each other with ORCA, as in the city with crowd routes
// (sim/city/city_simd.h), with the same levels of detail. Those who use an object are out of the way: nobody avoids them,
// and they cost nothing until they leave.
//
// Two groups face to face in a door never get through with ORCA (docs/journal.md, step 6). A walker who is stuck therefore
// squeezes through: for kSqueezeTicks it does not look at the others, who still avoid it.
//
// Away (track C1): when nobody watches the village, there are no bodies. A trip is an hour of arrival, from the length of the route
// and the speed that people get closer at in the full simulation; nothing is done until then. Positions are brought along the
// route when somebody needs them (catchUp). setAway() goes from one to the other between two ticks: walkers are put down where their
// time has brought them, or keep the rest of their route.
//
// The result does not depend on the threads: the update reads the state of the previous tick and writes only the walker's
// own; what changes the trips is done after it, on one thread, in ascending id.

namespace throng::village {

inline constexpr std::uint32_t kSqueezeTicks = 240; // 4 s
inline constexpr float kAwaySpeed = 0.70f; // of steer::kMaxSpeed (docs/journal.md)

class Walkers {
public:
    Walkers(const Village& village, const RunOptions& options);

    // Out of the way, at `position` (an open cell).
    void rest(std::uint32_t id, Vec2 position);
    void rest(std::uint32_t id) { rest(id, position_[id]); }
    // On the ground, on the way to `object`.
    void walkTo(std::uint32_t id, std::uint32_t object);

    // On the ground, without a destination.
    void stand(std::uint32_t id);

    void setAway(bool away);
    bool away() const { return away_; }
    // Away: brings this walker to where it is by now. Any thread, for different ids.
    void catchUp(std::uint32_t id);

    // Everything but the statistics.
    void save(ByteWriter& w) const;
    void load(ByteReader& r);
    // What has to be the same for load(): the options that change the days.
    void sign(ByteWriter& w) const { w.all(lod_.near, lod_.middle, lod_.far, trips_.budget()); }

    void step();
    std::uint32_t tick() const { return tick_; }

    // Those who reached their object in the last step, in ascending id. They stand there until rest() or walkTo().
    const std::vector<std::uint32_t>& arrived() const { return arrived_; }
    // Those who have not moved 1 m in the last 5 s. They keep trying.
    const std::vector<std::uint32_t>& stuck() const { return stuck_; }

    bool onGround(std::uint32_t id) const { return afoot_[id] != 0; }
    std::uint32_t groundCount() const { return away_ ? awayCount_ : count_; }
    Vec2 position(std::uint32_t id) const { return position_[id]; }
    Vec2 velocity(std::uint32_t id) const { return slot_[id] != kNone ? Vec2{cur_.vx[slot_[id]], cur_.vy[slot_[id]]} : Vec2{}; }
    // Ticks spent on the ground, and among them ticks spent squeezing through, summed over everyone.
    std::uint64_t groundTicks() const { return groundTicks_; }
    std::uint64_t squeezedTicks() const { return squeezedTicks_; }
    std::uint64_t neighborTests() const { return neighborTests_; }
    const NavStats& stats() const { return trips_.stats(); }
    const Trips& trips() const { return trips_; }
    JobSystem* jobs() const { return jobs_; }
    // The levels of detail are centered there; at first, on the middle of the village.
    void setCamera(Vec2 camera) { camera_ = camera; }

private:
    struct Bodies {
        std::vector<float> px, py, vx, vy;
        std::vector<std::uint32_t> id, cell; // cell of neighbors_, cx | cy << 16
        void resize(std::size_t n);
    };
    struct Event {
        std::uint32_t id;
        TripEvent kind;
    };
    struct alignas(64) Worker {
        orca::AgentScratch body;
        std::vector<Event> events;
        std::uint64_t squeezed = 0;
    };

    struct Due {
        std::uint32_t tick, id;
        bool operator>(const Due& o) const { return tick != o.tick ? tick > o.tick : id > o.id; }
    };
    // Away: when a walker arrives, from its position, now. Any thread, for different ids; then queue it.
    void computeArrival(std::uint32_t id);
    void schedule(std::uint32_t id) {
        computeArrival(id);
        due_.push({dueAt_[id], id});
    }
    template <typename F>
    void forEveryone(F&& f); // f(id), on every thread
    void stepAway();
    // Away, a trip goes straight through the well of a square. Whoever is there when bodies come back, or when they turn to something
    // else, moves to the nearest cell without a wall: from a wall there is no path.
    void leaveWall(std::uint32_t id);
    void putOnGround(std::uint32_t id);
    void removeFromGround(std::uint32_t id);
    void gatherRange(std::size_t begin, std::size_t end);
    void updateRange(std::size_t begin, std::size_t end, Worker& worker);
    std::uint32_t packCell(Vec2 p) const { return neighbors_.cellCoord(p.x) | neighbors_.cellCoord(p.y) << 16; }
    template <typename F>
    void inChunks(std::size_t chunk, F&& f); // f(begin, end, worker) over the ground, on every thread

    const NavGrid& grid_;
    Lod lod_;
    Vec2 camera_;
    std::unique_ptr<JobSystem> own_;
    JobSystem* jobs_; // null with one thread
    Trips trips_;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0, groundTicks_ = 0, squeezedTicks_ = 0;

    std::vector<Vec2> position_;      // by inhabitant
    std::vector<std::uint32_t> slot_; // by inhabitant: where they are in cur_, kNone at rest
    std::vector<std::uint32_t> squeezeUntil_; // by inhabitant: tick
    std::uint32_t count_ = 0;         // on the ground
    Bodies cur_;                      // the ground, in the cell order of the previous tick
    Bodies sorted_;                   // the same in the order of this tick, read-only during the update
    UniformGrid neighbors_;
    std::vector<Worker> workers_;
    std::vector<Event> events_;
    std::vector<std::uint32_t> arrived_, stuck_;

    std::vector<std::uint8_t> afoot_;     // by inhabitant: on the ground, away or not
    bool away_ = false;
    std::uint32_t awayCount_ = 0;         // on the ground
    std::vector<std::uint32_t> movedAt_;  // away, by inhabitant: tick of position_
    std::vector<std::uint32_t> dueAt_;    // away, by inhabitant: tick of the arrival, kNone without a trip
    std::priority_queue<Due, std::vector<Due>, std::greater<>> due_; // arrivals; those that dueAt_ does not confirm are void
};

} // namespace throng::village
