#include "sim/simulation.h"

#include "sim/drift/drift_sim.h"
#include "sim/grid/grid_sim.h"
#include "sim/naive/naive_sim.h"

#include <array>

namespace throng {

namespace {

constexpr std::array<std::string_view, 3> kNames = {"drift", "naive", "grid"};

} // namespace

std::unique_ptr<Simulation> makeSimulation(std::string_view impl, const ScenarioConfig& scenario,
                                           const RunOptions& options) {
    if (impl == "drift") {
        if (options.threads != 1) return nullptr;
        return std::make_unique<DriftSimulation>(scenario);
    }
    if (impl == "naive") {
        if (options.threads != 1) return nullptr;
        return std::make_unique<NaiveSimulation>(scenario);
    }
    if (impl == "grid") {
        if (options.threads != 1) return nullptr;
        return std::make_unique<GridSimulation>(scenario);
    }
    return nullptr;
}

std::span<const std::string_view> implementationNames() { return kNames; }

} // namespace throng
