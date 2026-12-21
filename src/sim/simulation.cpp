#include "sim/simulation.h"

#include "sim/city/city_sim.h"
#include "sim/drift/drift_sim.h"
#include "sim/grid/grid_sim.h"
#include "sim/naive/naive_sim.h"
#include "sim/simd/simd_sim.h"
#include "sim/soa/soa_sim.h"

#include <array>

namespace throng {

namespace {

constexpr std::array<std::string_view, 8> kNames = {"drift", "naive", "grid", "soa", "simd", "city-astar", "city-hpa", "city-flow"};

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
    if (impl == "soa") {
        if (options.threads != 1) return nullptr;
        return std::make_unique<SoaSimulation>(scenario);
    }
    if (impl == "simd") {
        if (scenario.agentCount > (1u << 29)) return nullptr; // ids must fit in 29 bits
        return std::make_unique<SimdSimulation>(scenario, options.threads);
    }
    if (impl == "city-astar" || impl == "city-hpa" || impl == "city-flow") {
        if (options.threads != 1) return nullptr;
        const NavMethod m = impl == "city-astar" ? NavMethod::AStar : impl == "city-hpa" ? NavMethod::Hpa : NavMethod::Flow;
        return std::make_unique<CitySimulation>(scenario, options, m);
    }
    return nullptr;
}

std::span<const std::string_view> implementationNames() { return kNames; }

} // namespace throng
