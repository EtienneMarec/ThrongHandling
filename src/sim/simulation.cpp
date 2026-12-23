#include "sim/simulation.h"

#include "sim/avoid/avoid_sim.h"
#include "sim/city/city_sim.h"
#include "sim/city/city_simd.h"
#include "sim/city/stroll_sim.h"
#include "sim/drift/drift_sim.h"
#include "sim/grid/grid_sim.h"
#include "sim/naive/naive_sim.h"
#include "sim/simd/simd_sim.h"
#include "sim/soa/soa_sim.h"
#include "sim/village/village_commute.h"

#include <array>
#include <stdexcept>

namespace throng {

namespace {

constexpr std::array<std::string_view, 33> kNames = {
    "drift",    "naive",     "grid",            "soa",           "simd",          "city-astar",
    "city-hpa", "city-flow", "city-astar-simd", "city-hpa-simd", "city-flow-simd", "city-flow-orca",
    "city-flow-orca-simd", "city-flow-mixed", "city-flow-mixed-simd",
    "avoid-separation", "avoid-orca", "avoid-rvo", "village-commute", "village-commute-both", "village-random", "village-fsm",
    "village-bt", "village-utility",
    "stroll-astar", "stroll-groups", "stroll-followers", "stroll-streets", "stroll-fields", "stroll-cache", "stroll-hops", "stroll-mixed", "stroll-one-place"};

} // namespace

std::unique_ptr<Simulation> makeSimulation(std::string_view impl, const ScenarioConfig& scenario,
                                           const RunOptions& options) {
    const bool avoid = impl == "avoid-separation" || impl == "avoid-orca" || impl == "avoid-rvo";
    if (avoid != (scenario.scene != SceneKind::None)) return nullptr; // scenes are for step 6 versions only
    if (avoid) {
        if (options.threads != 1 || scenario.agentCount > sceneCapacity(scenario.scene)) return nullptr;
        const AvoidMethod m = impl == "avoid-orca"  ? AvoidMethod::Orca
                              : impl == "avoid-rvo" ? AvoidMethod::Rvo
                                                    : AvoidMethod::Separation;
        return std::make_unique<AvoidSimulation>(scenario, m);
    }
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
    if (impl.substr(0, 8) == "village-") {
        try {
            using village::MindKind;
            for (const MindKind mind : {MindKind::Random, MindKind::StateMachine, MindKind::BehaviorTree, MindKind::Utility})
                if (impl == village::mindName(mind)) return std::make_unique<village::VillageSimulation>(scenario, options, mind);
            if (impl != "village-commute" && impl != "village-commute-both") return nullptr;
            return std::make_unique<village::CommuteSimulation>(scenario, options, impl == "village-commute-both");
        } catch (const std::invalid_argument&) { // the city is too small for a village
            return nullptr;
        }
    }
    if (const auto how = strollNamed(impl)) {
        if (options.crowdRoutes || options.lod.on()) return nullptr;
        return std::make_unique<StrollSimulation>(scenario, options, *how);
    }
    if (options.crowdRoutes && impl.substr(0, 9) != "city-flow") return nullptr;
    if (options.lod.on() && impl != "city-flow-orca" && impl != "city-flow-orca-simd") return nullptr;
    if (impl == "city-astar" || impl == "city-hpa" || impl == "city-flow") {
        if (options.threads != 1) return nullptr;
        const NavMethod m = impl == "city-astar" ? NavMethod::AStar : impl == "city-hpa" ? NavMethod::Hpa : NavMethod::Flow;
        return std::make_unique<CitySimulation>(scenario, options, m);
    }
    if (impl == "city-flow-orca" || impl == "city-flow-mixed") {
        if (options.threads != 1) return nullptr;
        const CityAvoidance a = impl == "city-flow-orca" ? CityAvoidance::Orca : CityAvoidance::Mixed;
        return std::make_unique<CitySimulation>(scenario, options, NavMethod::Flow, a);
    }
    if (impl == "city-flow-orca-simd" || impl == "city-flow-mixed-simd") {
        const CityAvoidance a = impl == "city-flow-orca-simd" ? CityAvoidance::Orca : CityAvoidance::Mixed;
        return std::make_unique<CitySimdSimulation>(scenario, options, NavMethod::Flow, a);
    }
    if (impl == "city-astar-simd" || impl == "city-hpa-simd" || impl == "city-flow-simd") {
        if (scenario.agentCount > (1u << 29)) return nullptr; // ids must fit in 29 bits
        const NavMethod m = impl == "city-astar-simd" ? NavMethod::AStar
                            : impl == "city-hpa-simd" ? NavMethod::Hpa
                                                      : NavMethod::Flow;
        return std::make_unique<CitySimdSimulation>(scenario, options, m);
    }
    return nullptr;
}

std::span<const std::string_view> implementationNames() { return kNames; }

} // namespace throng
