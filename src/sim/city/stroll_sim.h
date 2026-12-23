#pragma once

#include "sim/avoid/orca_agent.h"
#include "sim/common/job_system.h"
#include "sim/common/uniform_grid.h"
#include "sim/nav/astar.h"
#include "sim/nav/flow_field.h"
#include "sim/simulation.h"

#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <vector>

// Track C5: passers-by. They fill the streets of the city of sim/nav/city.h without a reason to be anywhere, so they do not all need a path of
// their own. Buildings are shut: people walk in the streets and across the squares. The versions differ only by how somebody knows where to go next:
//   Astar      the reference: a search for each trip, between places drawn from the seed, within a budget of cells per tick;
//   Groups     seven people in ten walk in groups of 2 to 5: the first one searches, the others keep a place beside or behind;
//   Followers  at the end of a trip, one in two walks behind somebody nearby for 20 to 60 s instead, when there is somebody;
//   Streets    no destination: a street at random at every crossroads, never back;
//   Fields     a flow field for each place, built once;
//   Cache      a path already found to the same place that crosses the same square of 16 m, if one of its cells is in sight; else a search;
//   Hops       a table that gives, for every pair of crossroads, the next one;
//   Mixed      Groups, Followers and Cache together;
//   OnePlace   a control: Astar, but every trip goes to the same place, or comes back from it.
// Everybody avoids everybody with ORCA. At the end of a trip people go on from where they are.
//
// A tick is plan(), on one thread: searches and choices, in the order of the ids; then walk(), on every thread: each one reads the state of the
// tick before and writes only their own.

namespace throng {

enum class Stroll : std::uint8_t { Astar, Groups, Followers, Streets, Fields, Cache, Hops, Mixed, OnePlace };
inline constexpr std::array<std::string_view, 9> kStrollNames = {"stroll-astar", "stroll-groups", "stroll-followers", "stroll-streets", "stroll-fields",
                                                                 "stroll-cache", "stroll-hops",   "stroll-mixed",     "stroll-one-place"};
std::optional<Stroll> strollNamed(std::string_view name);

// The crossroads of the city, and the streets between them.
class StreetGraph {
public:
    explicit StreetGraph(const NavGrid& grid);
    std::uint32_t side() const { return side_; }
    std::uint32_t count() const { return side_ * side_; }
    Vec2 center(std::uint32_t node) const;
    // The neighbors of `node`; returns how many.
    std::uint32_t neighbors(std::uint32_t node, std::array<std::uint32_t, 4>& out) const;
    // The crossroads at both ends of the street where `p` is (the same one twice on a crossroads, or on a square: the nearest). Always in sight.
    std::array<std::uint32_t, 2> ends(Vec2 p) const;

private:
    std::uint32_t side_ = 1; // crossroads on each side
};

class StrollSimulation final : public Simulation {
public:
    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;

    // `draw`: other trips in the same city.
    StrollSimulation(const ScenarioConfig& scenario, const RunOptions& options, Stroll how, std::uint32_t draw = 0);

    std::string_view name() const override { return kStrollNames[static_cast<std::size_t>(how_)]; }
    void step() override {
        plan();
        walk();
    }
    void plan();
    void walk();
    // Cells searched per tick, from now on.
    void setPathBudget(std::uint32_t cells) { budget_ = cells; }
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return static_cast<std::uint32_t>(people_.size()); }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    const NavGrid* navGrid() const override { return &grid_; }
    const NavStats* navStats() const override { return &stats_; }
    JobSystem* jobSystem() override { return &jobs_; }

    Vec2 position(std::uint32_t id) const { return people_[id].position; }
    // The one they walk with or behind, or kNone.
    std::uint32_t leader(std::uint32_t id) const { return people_[id].leader; }
    // In a group, and not the first one of it.
    bool isMember(std::uint32_t id) const { return people_[id].rank > 0; }
    // Of every trip that is over: meters walked over meters in a straight line.
    const std::vector<float>& detours() const { return detours_; }
    // Tables, fields and stored paths.
    std::size_t memoryBytes() const;

private:
    enum class Walk : std::uint8_t { Path, Field, Street, Hop, Behind, Wait };
    struct alignas(64) Person {
        Vec2 position, velocity;
        Walk walk = Walk::Wait;
        std::uint8_t groupSize = 1, rank = 0; // 0: leads, or walks alone
        bool arrived = false, crossed = false, lost = false; // set by walk(), read by the next plan(): end of the trip, crossroads, no way on
        std::uint32_t leader = kNone, until = kNone; // walks behind them, until this tick
        Vec2 lastSeen;                        // of the leader
        std::uint32_t place = kNone;          // destination
        std::uint32_t node = kNone, from = kNone, lastNode = kNone; // Street, Hop: crossroads it walks to, the one before, the last one
        Vec2 lane;                            // from the middle of a crossroads
        std::uint32_t waypoint = 0, waitingSince = kNone;
        std::uint32_t checkTick = 0;
        Vec2 checkpoint, start;
        float walked = 0.0f;                  // m, since `start`
        std::vector<std::uint32_t> path;
    };

    bool has(Stroll part) const { return how_ == part || (how_ == Stroll::Mixed && (part == Stroll::Groups || part == Stroll::Followers || part == Stroll::Cache)); }
    void nextTrip(std::uint32_t id);
    bool followSomebody(std::uint32_t id);
    void ask(std::uint32_t id); // a search, or what stands for it
    bool fromCache(Person& p) const;
    void remember(const Person& p);
    std::size_t cacheIndex(Vec2 from, std::uint32_t place) const;
    void nextStreet(std::uint32_t id);
    std::uint32_t nextOf(const Person& p) const; // Hop: the crossroads after p.node, or kNone
    void serve();
    void begin(Person& p, Walk walk);
    void buildFields();
    void buildHops();
    std::uint32_t goalCell(const Person& p) const;
    // walk(): the velocity they want. Changes nothing but their own state.
    Vec2 desired(std::uint32_t id, Person& p) const;
    Vec2 behind(Person& p) const;
    void endTrip(std::uint32_t id);
    void giveUp(std::uint32_t id);
    void checkProgress(std::uint32_t id);

    Stroll how_;
    std::uint64_t citySeed_, seed_; // seed_: people and trips
    std::uint32_t budget_;
    JobSystem jobs_;
    NavGrid grid_;
    float side_ = 0.0f;
    std::uint32_t tick_ = 0;

    std::vector<std::uint32_t> places_; // cells
    std::vector<Vec2> goals_;
    std::unique_ptr<StreetGraph> streets_;
    std::vector<std::uint16_t> nextNode_; // Hops: [to * count + from]
    std::vector<std::uint16_t> nodeSteps_; // and how many streets
    std::vector<nav::FlowField> fields_;
    struct Known {
        std::uint32_t path = kNone, from = 0; // in known_, and where it enters the square
    };
    std::vector<Known> cache_;                             // [square * places + place]
    std::vector<std::vector<std::uint32_t>> known_;
    std::uint32_t squares_ = 0;                            // on each side

    nav::AStar search_;
    std::deque<std::uint32_t> queue_;
    std::uint32_t active_ = kNone;

    std::vector<Person> people_;
    UniformGrid neighbors_;
    std::vector<std::uint32_t> cells_;
    std::vector<Vec2> positions_, velocities_;      // by id, at the start of the tick: what the others see
    std::vector<orca::Body> sorted_;                // in the order of neighbors_
    std::vector<orca::AgentScratch> scratch_;       // by worker
    NavStats stats_;
    std::vector<float> detours_;
};

} // namespace throng
