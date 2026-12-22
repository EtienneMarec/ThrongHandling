#pragma once

#include "sim/avoid/orca_agent.h"
#include "sim/city/route_service.h"
#include "sim/common/job_system.h"
#include "sim/simd/separation8.h"
#include "sim/simulation.h"

#include <memory>
#include <vector>

// The city of city_sim.h with the storage of the simd version: positions and velocities in arrays sorted by grid cell,
// separation and forces 8 agents at a time, on one or several threads. Bit-identical to CitySimulation, statistics
// included, for any thread count.
//
// A tick:
//   1. the path service (RouteService::serve), on one thread: its queue is ordered;
//   2. the counting sort and the copy into cell order, in parallel;
//   3. the update, in chunks of slots, in parallel. Following a route is scalar (it walks the agent's own path), the
//      rest is 8-wide. An agent that asks for a route (lost, arrived, given up) only leaves an event;
//   4. the events, on one thread, in the order the reference handles them: ascending id, lost agents first.
//
// With CityAvoidance::Orca the storage, the threads and the rest of the tick are the same, but each agent's velocity comes
// from sim/avoid/orca_agent.h, one agent at a time. With CityAvoidance::Mixed, those in a crowd use the separation.

namespace throng {

class CitySimdSimulation final : public Simulation {
public:
    CitySimdSimulation(const ScenarioConfig& scenario, const RunOptions& options, NavMethod method,
                       CityAvoidance avoidance = CityAvoidance::Separation);

    std::string_view name() const override {
        if (avoidance_ == CityAvoidance::Orca) return "city-flow-orca-simd";
        if (avoidance_ == CityAvoidance::Mixed) return "city-flow-mixed-simd";
        return method_ == NavMethod::AStar ? "city-astar-simd"
               : method_ == NavMethod::Hpa ? "city-hpa-simd"
                                           : "city-flow-simd";
    }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return count_; }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }
    const NavGrid* navGrid() const override { return &grid_; }
    const NavStats* navStats() const override { return &routes_->stats(); }
    JobSystem* jobSystem() override { return jobs_.get(); }

private:
    struct Agents {
        static constexpr std::size_t kPad = 8; // 8-wide loads and stores may run past the last agent
        std::vector<float> px, py, vx, vy;
        std::vector<std::uint32_t> id, cell; // cell of neighbors_, cx | cy << 16
        void resize(std::size_t n);
    };

    enum class EventKind : std::uint8_t { Lost, Arrived, GivenUp };
    struct Event {
        std::uint32_t id;
        std::uint32_t slot;
        EventKind kind;
    };
    struct alignas(64) Worker {
        SeparationScratch separation;
        orca::AgentScratch body;
        std::vector<Event> events;
    };

    void countCrowd();
    void gatherRange(std::size_t begin, std::size_t end);
    // Next state of slots [begin, end); begin is a multiple of 8.
    void updateRange(std::size_t begin, std::size_t end, Worker& worker);
    // New velocities of slots [i, i + lanes) from the ones they want: separation and forces, or ORCA and Mixed.
    void steerSeparation(std::size_t i, std::size_t lanes, const float* desiredX, const float* desiredY, Worker& worker,
                         __m256& outX, __m256& outY) const;
    // Only the lanes of `deciding`; the others keep their velocity (step 7).
    void steerBodies(std::size_t i, std::size_t lanes, unsigned deciding, const float* desiredX, const float* desiredY,
                     Worker& worker, __m256& outX, __m256& outY) const;
    Vec2 camera() const { return {side_ * 0.5f, side_ * 0.5f}; }
    void applyEvents();
    std::uint32_t packCell(Vec2 p) const { return neighbors_.cellCoord(p.x) | neighbors_.cellCoord(p.y) << 16; }

    NavMethod method_;
    CityAvoidance avoidance_;
    Lod lod_;
    std::uint32_t count_ = 0;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;
    std::uint64_t neighborTests_ = 0;

    NavGrid grid_;
    std::unique_ptr<RouteService> routes_;
    std::vector<Route> route_; // by id; position is current only while the agent waits (or asks)
    Agents cur_;               // state at the start of the tick, in the cell order of the previous tick
    Agents sorted_;            // the same state in this tick's cell order; read-only during the update
    UniformGrid neighbors_;
    std::unique_ptr<JobSystem> jobs_; // null with one thread
    std::vector<Worker> workers_;
    std::vector<Event> events_;
};

} // namespace throng
