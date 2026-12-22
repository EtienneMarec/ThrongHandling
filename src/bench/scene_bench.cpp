#include "bench/bench.h"
#include "bench/scene_metrics.h"
#include "core/clock.h"
#include "sim/avoid/avoid_sim.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>

namespace throng {

int runSceneReport(const Options& o, std::ostream& out, std::ostream& err) {
    auto make = [&] { return makeSimulation(o.impl, o.scenario, o.run); };
    auto measured = make(), timed = make();
    auto* sim = dynamic_cast<AvoidSimulation*>(measured.get());
    auto* clocked = dynamic_cast<AvoidSimulation*>(timed.get());
    if (!sim || !clocked) {
        err << "--scene-report needs --scene, an avoid-* version and at most " << sceneCapacity(o.scenario.scene)
            << " agents\n";
        return 2;
    }

    // The same run twice: once with the metrics, once timed with nothing between the ticks.
    SceneMetrics metrics(sim->scene());
    std::ofstream places;
    if (!o.positionsCsv.empty()) {
        const auto parent = std::filesystem::path(o.positionsCsv).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        places.open(o.positionsCsv);
        if (!places) {
            err << "cannot write " << o.positionsCsv << '\n';
            return 2;
        }
        places << "tick,id,x_m,y_m,direction\n";
    }
    auto writePlaces = [&] {
        if (!places.is_open() || sim->tick() % o.positionsEvery != 0) return;
        for (std::uint32_t id = 0; id < sim->agentCount(); ++id) {
            if (!sim->present(id)) continue;
            const Vec2 p = sim->positions()[id];
            places << sim->tick() << ',' << id << ',' << p.x << ',' << p.y << ',' << sim->scene().agents[id].direction << '\n';
        }
    };
    writePlaces();
    while (sim->tick() < o.ticks && sim->presentCount() > 0) {
        sim->step();
        metrics.add(sim->tick(), sim->positions(), sim->velocities(), sim->finishTicks());
        writePlaces();
    }
    std::uint64_t agentTicks = 0;
    std::int64_t ns = 0;
    while (clocked->tick() < sim->tick()) {
        agentTicks += clocked->presentCount();
        const std::int64_t start = nowNs();
        clocked->step();
        ns += nowNs() - start;
    }
    std::vector<AgentSnapshot> a, b;
    sim->snapshot(a);
    clocked->snapshot(b);
    if (fingerprint(a) != fingerprint(b)) {
        err << "the two runs of the scene differ\n";
        return 1;
    }

    const SceneReport r = metrics.report();
    const double nsPerAgentTick = static_cast<double>(ns) / static_cast<double>(agentTicks);
    const double infeasibleShare = static_cast<double>(sim->infeasible()) / static_cast<double>(agentTicks);
    if (!o.summaryCsv.empty()) {
        const auto parent = std::filesystem::path(o.summaryCsv).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
        std::ofstream f(o.summaryCsv, std::ios::app);
        if (!f) {
            err << "cannot write " << o.summaryCsv << '\n';
            return 2;
        }
        if (fresh) {
            f << "scene,impl,agents,seed,ticks,finished_share,time_ratio_p50,time_ratio_p95,overlaps_per_agent_tick,"
                 "depth_p99_m,depth_max_m,door_flow_per_s,door_passages,stuck_events,stuck_share,ns_per_agent_tick,"
                 "infeasible_share,mean_acceleration,final_fingerprint\n";
        }
        f << sceneName(o.scenario.scene) << ',' << o.impl << ',' << o.scenario.agentCount << ',' << o.scenario.seed
          << ',' << sim->tick() << ',' << r.finishedShare << ',' << r.timeRatioP50 << ',' << r.timeRatioP95 << ','
          << r.overlapsPerAgentTick << ',' << r.depthP99 << ',' << r.depthMax << ',' << r.doorFlow << ','
          << r.doorPassages << ',' << r.stuckEvents << ',' << r.stuckShare << ',' << nsPerAgentTick << ','
          << infeasibleShare << ',' << r.meanAcceleration << ',' << std::hex
          << std::setw(16) << std::setfill('0') << fingerprint(a) << '\n';
    }
    out << sceneName(o.scenario.scene) << ' ' << o.impl << " agents=" << o.scenario.agentCount
        << " seed=" << o.scenario.seed << " ticks=" << sim->tick() << " finished=" << r.finishedShare
        << " time_ratio_p50=" << r.timeRatioP50 << " p95=" << r.timeRatioP95
        << " overlaps_per_agent_tick=" << r.overlapsPerAgentTick << " depth_p99_m=" << r.depthP99
        << " max=" << r.depthMax << " door_flow=" << r.doorFlow << "/s passages=" << r.doorPassages
        << " stuck_events=" << r.stuckEvents << " stuck_share=" << r.stuckShare
        << " ns_per_agent_tick=" << nsPerAgentTick << " infeasible=" << infeasibleShare << " mean_acceleration=" << r.meanAcceleration << '\n';
    return 0;
}

} // namespace throng
