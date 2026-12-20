#pragma once

#include "core/fingerprint.h"
#include "core/scenario.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Interface shared by every simulation version (naive, grid, SoA, parallel, ...).
//
// One virtual call per tick, not per agent: the interface itself must not cost anything measurable.
// The bench times step() only; snapshot() and the fingerprint are computed outside the timed region.

namespace throng {

struct RunOptions {
    std::uint32_t threads = 1;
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
};

// Returns nullptr if `impl` is unknown or does not support the requested options.
std::unique_ptr<Simulation> makeSimulation(std::string_view impl, const ScenarioConfig& scenario,
                                           const RunOptions& options);

std::span<const std::string_view> implementationNames();

} // namespace throng
