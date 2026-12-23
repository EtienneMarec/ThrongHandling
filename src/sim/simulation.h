#pragma once

#include "core/fingerprint.h"
#include "core/scenario.h"
#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Interface shared by every simulation version (naive, grid, SoA, parallel, ...).
//
// One virtual call per tick, not per agent: the interface itself must not cost anything measurable.
// The bench times step() only; snapshot() and the fingerprint are computed outside the timed region.

namespace throng {

class JobSystem;

// Step 7: distances to the camera, in meters, where agents start to think less often (sim/city/lod.h). The camera stands in
// the middle of the world. By default every agent is near.
struct Lod {
    float near = std::numeric_limits<float>::infinity();
    float middle = std::numeric_limits<float>::infinity();
    float far = std::numeric_limits<float>::infinity();

    bool on() const { return near < std::numeric_limits<float>::infinity(); }
};

struct RunOptions {
    std::uint32_t threads = 1;
    // Step 5: path work allowed per tick, in node expansions (A*) or settled cells (flow fields). A count of work,
    // not a time, so a run does the same work on any machine.
    std::uint32_t pathBudget = 20000;
    // Step 6d: flow fields only. Rebuilds the fields in turn with the cost of the crowd (sim/nav/crowd_map.h).
    bool crowdRoutes = false;
    Lod lod; // step 7: city-flow-orca versions only
    // Track C1, village versions: the village starts with nobody to watch it (sim/village/walkers.h), and people then decide every so many ticks.
    bool away = false;
    std::uint32_t awayDecisionTicks = 30;
    JobSystem* jobs = nullptr; // village versions: threads shared with others, instead of its own
};

// Step 5: what the path service did since construction.
struct NavStats {
    std::uint64_t requests = 0; // routes asked for
    std::uint64_t served = 0;   // routes delivered
    std::uint64_t work = 0;     // node expansions (A*) or settled cells (flow fields)
    std::uint64_t arrivals = 0; // agents that reached their destination
    std::uint64_t stuck = 0;    // routes given up because the agent stopped making progress
    std::uint64_t replans = 0;  // A*, HPA*: new routes to the same destination after being pushed off the path
    std::uint64_t setupWork = 0; // HPA*: cells settled to build the abstract graph, once, before the first tick
    std::uint32_t queued = 0;   // requests waiting now (agents for A*, fields for flow fields)
    std::vector<std::uint32_t> waits; // ticks from request to route, one per served request, in serving order
    std::vector<std::uint32_t> stuckCells; // cell where each route was given up, in order
    struct Trip {
        std::uint32_t ticks; // from the choice of the destination to the arrival
        float meters;        // between the two places, in a straight line
    };
    std::vector<Trip> trips;               // routes walked to their end, in order
};

class Simulation {
public:
    virtual ~Simulation() = default;

    virtual std::string_view name() const = 0;
    virtual void step() = 0;
    virtual std::uint32_t tick() const = 0;
    virtual std::uint32_t agentCount() const = 0;
    virtual float worldSide() const = 0;

    // Fills `out` with the canonical state, sorted by agent id.
    virtual void snapshot(std::vector<AgentSnapshot>& out) const = 0;

    // Candidate neighbor pairs tested for separation since construction (distance computed), counted per agent:
    // the work the neighbor search leaves to do. 0 for versions without neighbors.
    virtual std::uint64_t neighborTests() const { return 0; }

    // Step 5 versions: the walls, and the path service counters. nullptr for the others.
    virtual const NavGrid* navGrid() const { return nullptr; }
    virtual const NavStats* navStats() const { return nullptr; }

    // Step 6: false for an agent that has left the scene.
    virtual bool present(std::uint32_t /*id*/) const { return true; }

    // The threads of this version, for the bench's thread trace; nullptr without a job system.
    virtual JobSystem* jobSystem() { return nullptr; }
};

// Returns nullptr if `impl` is unknown or does not support the requested options.
std::unique_ptr<Simulation> makeSimulation(std::string_view impl, const ScenarioConfig& scenario,
                                           const RunOptions& options);

std::span<const std::string_view> implementationNames();

} // namespace throng
