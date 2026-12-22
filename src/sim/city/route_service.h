#pragma once

#include "sim/nav/astar.h"
#include "sim/nav/crowd_map.h"
#include "sim/nav/flow_field.h"
#include "sim/nav/hpa.h"
#include "sim/nav/nav_grid.h"
#include "sim/nav/walls.h"
#include "sim/simulation.h"

#include <deque>
#include <memory>
#include <span>
#include <vector>

// The rules of the city layer that do not depend on how agents are stored or on the threads, shared by every version
// (city_sim.h, the scalar reference, and city_simd.h) so that they compute the same bits: destinations, the path
// service with its budget, following a route, walls.
//
// Threads: desiredVelocity and moveWithWalls may run for different agents at once. Everything that asks for a route
// or changes the statistics must run on one thread, in ascending agent id: the order of the queue depends on it.

namespace throng {

enum class NavMethod { AStar, Hpa, Flow };
// How the agents of the city keep apart. Mixed: ORCA, but separation for the agents in a crowd (orca::crowded).
enum class CityAvoidance { Separation, Orca, Mixed };

inline constexpr float kPlaceRadius = 4.0f;  // m; a destination is a place: reached anywhere inside this distance
inline constexpr std::uint32_t kProgressTicks = 300; // progress check period (5 s), counted from the route's start
inline constexpr float kMinProgress = 1.0f;  // m; less than this between two checks gives the route up

// The route of one agent. One cache line, so that threads working on different agents never share one.
struct alignas(64) Route {
    static constexpr std::uint32_t kNotWaiting = 0xFFFFFFFFu;

    Vec2 position;                            // of the agent; must be current whenever the agent asks or waits
    std::uint32_t destination = 0;            // index into destinationCells()
    std::uint32_t waitingSince = kNotWaiting; // tick of the request, while the agent has no route
    std::uint32_t waypoint = 0;               // A*, HPA*: index into path of the cell it walks to
    std::uint32_t checkTick = 0;              // tick of the last progress check (or of the route's start)
    Vec2 checkpoint;                          // position at that check
    std::vector<std::uint32_t> path;          // A*, HPA*: cells from where it asked to the destination

    bool waiting() const { return waitingSince != kNotWaiting; }
};

class RouteService {
public:
    RouteService(const NavGrid& grid, NavMethod method, std::uint32_t destinations, std::uint64_t seed,
                 std::uint32_t budget, bool crowdRoutes = false);

    // Routes that avoid the crowd (flow fields only). Once every field is built, they are rebuilt in turn, for ever, with
    // the cost of the crowd (nav::CrowdMap); agents follow the old field until the new one is complete. The crowd is
    // counted every kCrowdSampleTicks: when watchesCrowd() says so, before serve(), the simulation calls countAgent() once
    // per agent, in any order, then endCount().
    bool watchesCrowd(std::uint32_t tick) const { return crowd_ && tick % kCrowdSampleTicks == 0; }
    void countAgent(const Route& a, Vec2 position) {
        if (a.waiting()) return;
        const std::uint32_t cell = grid_.cellAt(position);
        crowd_->add(cell, fields_[a.destination].direction[cell]);
    }
    // Same as countAgent(), for several threads at once.
    void countAgentShared(const Route& a, Vec2 position) {
        if (a.waiting()) return;
        const std::uint32_t cell = grid_.cellAt(position);
        crowd_->addShared(cell, fields_[a.destination].direction[cell]);
    }
    void endCount() { crowd_->endSample(); }
    // Threads for the work of serve() that can be split without changing its result; null for none.
    void useJobs(JobSystem* jobs) { jobs_ = jobs; }

    // One tick of path work, within the budget. routes[id] is the route of agent id.
    void serve(std::span<Route> routes, std::uint32_t tick);

    // A new walker on a random walkable cell (sets a.position), with a destination and a request for its route.
    void spawn(std::uint32_t id, Route& a, std::uint32_t tick);
    // The agent reached its place: counted, and another walker comes in under the same id.
    void arrive(std::uint32_t id, Route& a, std::uint32_t tick);
    // No progress: another destination.
    void giveUp(std::uint32_t id, Route& a, std::uint32_t tick);
    // Pushed off its path: a new route to the same destination.
    void replan(std::uint32_t id, Route& a, std::uint32_t tick);

    // Velocity an agent that has a route wants, at `position`; advances its waypoint. Sets `lost` (and returns zero)
    // if it sees no cell of its path any more: it must then replan().
    Vec2 desiredVelocity(Route& a, Vec2 position, bool& lost) const;
    // Next position from p moving to `to`, with the walls (velocity components zeroed where a wall stops it).
    Vec2 moveWithWalls(Vec2 p, Vec2 to, Vec2& velocity) const { return throng::moveWithWalls(grid_, p, to, velocity); }

    Vec2 goal(const Route& a) const { return goals_[a.destination]; }
    const std::vector<std::uint32_t>& destinationCells() const { return destinations_; }
    const NavStats& stats() const { return stats_; }

private:
    static constexpr std::uint32_t kNobody = 0xFFFFFFFFu;
    static constexpr std::uint32_t kHpaCluster = 16;
    static constexpr std::uint32_t kCrowdSampleTicks = 15;
    static constexpr std::uint32_t kRebuildShare = 2; // rebuilding the fields gets 1 / kRebuildShare of the path budget

    template <typename Search>
    void servePathsWith(Search& search, std::span<Route> routes, std::uint32_t tick);
    void serveFlow(std::span<Route> routes, std::uint32_t tick);
    void rebuildFields();
    void updateCrowd();
    // True if the segment crosses walkable cells only (a corner between two walls blocks it). Up to 64 cells.
    bool clearLine(Vec2 from, Vec2 to) const;
    // Random point in a random walkable cell, drawn from (seed, id, tick).
    Vec2 spawnPosition(std::uint32_t id, std::uint32_t tick) const;
    // Draws a destination other than the current one (when there is another) and asks for a route.
    void chooseDestination(std::uint32_t id, Route& a, std::uint32_t tick);
    void request(std::uint32_t id, Route& a, std::uint32_t tick);
    // The agent has its route: records the wait, starts the progress checks.
    void routeServed(Route& a, std::uint32_t tick);

    NavMethod method_;
    std::uint64_t seed_;
    std::uint32_t budget_;
    const NavGrid& grid_;
    std::vector<std::uint32_t> destinations_; // cell of each destination
    std::vector<Vec2> goals_;                 // and its center

    NavStats stats_;
    std::unique_ptr<nav::AStar> search_;
    std::unique_ptr<nav::HpaGraph> hpaGraph_;
    std::unique_ptr<nav::HpaSearch> hpa_;
    std::deque<std::uint32_t> queue_;    // A*, HPA*: agents waiting for a search, oldest first
    std::uint32_t active_ = kNobody;     // A*, HPA*: agent whose search is running
    struct TripStart {
        Vec2 position;
        std::uint32_t tick = 0;
    };
    std::vector<TripStart> tripStart_;   // by id, for NavStats::trips
    std::vector<nav::FlowField> fields_; // flow: one per destination
    std::unique_ptr<nav::FlowFieldBuilder> builder_;
    std::uint32_t building_ = 0;         // flow: destination whose field is being built
    std::unique_ptr<nav::CrowdMap> crowd_; // flow with crowd routes, or null
    JobSystem* jobs_ = nullptr;
    nav::FlowField next_;                // the field being rebuilt
    std::uint32_t rebuilding_ = 0;       // and its destination
    bool rebuildStarted_ = false;
};

} // namespace throng
