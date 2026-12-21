#pragma once

#include "sim/common/neighbor_sum.h"
#include "sim/common/uniform_grid.h"
#include "sim/nav/astar.h"
#include "sim/nav/flow_field.h"
#include "sim/nav/hpa.h"
#include "sim/simulation.h"

#include <deque>
#include <memory>
#include <vector>

// Step 5: agents walking between shared destinations through the city of sim/nav/city.h. Single-thread scalar
// reference of this layer: later versions of the layer must match its fingerprint.
//
// Each agent walks to one of `destinations` places (cell centers on streets, drawn from the seed; reached within
// 4 m). Sources and sinks: an agent that arrives enters the place, and comes back as a new walker on a random
// walkable cell, with a new destination (any of them). Its route comes from a path service with a budget of work
// per tick (RunOptions::pathBudget):
//   - A*: one search per route, from the agent's cell to the destination's. Requests wait in a first-in first-out
//     queue; a search too long for what is left of a tick's budget goes on at the next tick (time slicing).
//   - HPA*: the same queue and budget, searches on the abstract graph of sim/nav/hpa.h (clusters of kHpaCluster
//     cells, built once at the start; its work is NavStats::setupWork, not counted in the budget).
//   - Flow fields: one field per destination, built once, in destination order, with the same budget. An agent
//     whose field is not complete yet waits.
// A waiting agent stands (desired velocity zero); separation still pushes it. Moving: arrive at the next waypoint
// (A*) or along the field's direction (flow), separation from neighbors (as in step 1, sum in id order), no wander.
// Walls stop the move: the agent slides along them (one axis kept) or stays. It never enters a wall cell, and never
// crosses a wall corner diagonally.
// Separation alone cannot untangle two opposite flows in a 2 m door (local avoidance is step 6), so, as games do, an
// agent that has not moved 1 m in 5 s (counted from the start of its route) gives the route up and draws another
// destination.

namespace throng {

enum class NavMethod { AStar, Hpa, Flow };

class CitySimulation final : public Simulation {
public:
    CitySimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method);

    std::string_view name() const override {
        return method_ == NavMethod::AStar ? "city-astar" : method_ == NavMethod::Hpa ? "city-hpa" : "city-flow";
    }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(agents_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }
    const NavGrid* navGrid() const override { return &grid_; }
    const NavStats* navStats() const override { return &stats_; }

    // Destination points, in index order.
    const std::vector<std::uint32_t>& destinationCells() const { return destinations_; }

private:
    static constexpr std::uint32_t kNotWaiting = 0xFFFFFFFFu;

    struct Agent {
        Vec2 position;
        Vec2 velocity;
        std::uint32_t destination = 0;          // index into destinations_
        std::uint32_t waitingSince = kNotWaiting; // tick of the request, while the agent has no route
        std::uint32_t waypoint = 0;             // A*: index into path of the cell it walks to
        Vec2 checkpoint;                        // position at the last progress check (or at the route's start)
        std::uint32_t checkTick = 0;            // tick of that check
        std::vector<std::uint32_t> path;        // A*: cells from where it asked to the destination
    };

    static constexpr std::uint32_t kHpaCluster = 16;

    void servePaths();
    template <typename Search>
    void servePathsWith(Search& search);
    void serveFlow();
    Vec2 desiredVelocity(std::uint32_t id, Agent& a);
    // True if the segment crosses walkable cells only (a corner between two walls blocks it). Up to 64 cells.
    bool clearLine(Vec2 from, Vec2 to) const;
    // Asks for a route to the agent's current destination; the agent waits until it has one.
    void requestRoute(std::uint32_t id, std::uint32_t tick);
    // Next position from p moving to `to`, with the walls (velocity components zeroed where a wall stops it).
    Vec2 moveWithWalls(Vec2 p, Vec2 to, Vec2& velocity) const;
    bool open(Vec2 p) const;
    // Random point in a random walkable cell, drawn from (seed, id, tick).
    Vec2 spawnPosition(std::uint32_t id, std::uint32_t tick) const;
    // Draws a destination other than the current one (when there is another) and asks for a route.
    void chooseDestination(std::uint32_t id, std::uint32_t tick);
    // The agent has its route: records the wait, starts the progress checks.
    void routeServed(Agent& a, std::uint32_t tick);

    NavMethod method_;
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint32_t budget_ = 0;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;

    NavGrid grid_;
    std::vector<std::uint32_t> destinations_; // cell of each destination
    std::vector<Agent> agents_;               // by id
    std::vector<Vec2> positions_;             // by id, this tick (neighbors read these)
    std::vector<Vec2> nextPosition_, nextVelocity_;
    UniformGrid neighbors_;
    std::vector<NeighborTerm> terms_;

    // Path service.
    NavStats stats_;
    std::unique_ptr<nav::AStar> search_;
    std::unique_ptr<nav::HpaGraph> hpaGraph_;
    std::unique_ptr<nav::HpaSearch> hpa_;
    std::deque<std::uint32_t> queue_;            // A*: agents waiting for a search, oldest first
    std::uint32_t active_ = kNotWaiting;         // A*: agent whose search is running
    std::vector<nav::FlowField> fields_;         // flow: one per destination
    std::unique_ptr<nav::FlowFieldBuilder> builder_;
    std::uint32_t building_ = 0;                 // flow: destination whose field is being built
};

} // namespace throng
