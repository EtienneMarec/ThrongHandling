#pragma once

#include "sim/avoid/orca_agent.h"
#include "sim/city/route_service.h"
#include "sim/common/neighbor_sum.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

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
//
// With CityAvoidance::Orca (step 6), agents are bodies that avoid each other and the walls with sim/avoid/orca_agent.h
// instead of the separation; everything else is the same (step 7: sim/city/lod.h spaces out their decisions). With CityAvoidance::Mixed, those in a crowd use the separation.

namespace throng {

class CitySimulation final : public Simulation {
public:
    CitySimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method,
                   CityAvoidance avoidance = CityAvoidance::Separation);

    std::string_view name() const override {
        if (avoidance_ == CityAvoidance::Orca) return "city-flow-orca";
        if (avoidance_ == CityAvoidance::Mixed) return "city-flow-mixed";
        return method_ == NavMethod::AStar ? "city-astar" : method_ == NavMethod::Hpa ? "city-hpa" : "city-flow";
    }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(agents_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }
    const NavGrid* navGrid() const override { return &grid_; }
    const NavStats* navStats() const override { return &routes_->stats(); }

    // Destination points, in index order.
    const std::vector<std::uint32_t>& destinationCells() const { return routes_->destinationCells(); }

private:
    NavMethod method_;
    CityAvoidance avoidance_;
    Lod lod_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;

    NavGrid grid_;
    std::unique_ptr<RouteService> routes_;
    std::vector<Route> agents_;   // by id; positions are current at all times
    std::vector<Vec2> velocity_;  // by id
    std::vector<Vec2> positions_; // by id, this tick (neighbors read these)
    std::vector<Vec2> nextPosition_, nextVelocity_;
    UniformGrid neighbors_;
    std::vector<NeighborTerm> terms_;
    orca::AgentScratch body_;
};

} // namespace throng
