#include "bench/bench.h"
#include "core/fingerprint.h"
#include "sim/village/village_commute.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>

namespace throng {

int runVillageReport(const Options& o, std::ostream& out, std::ostream& err) {
    using namespace village;
    const auto made = makeSimulation(o.impl, o.scenario, o.run);
    auto* sim = dynamic_cast<CommuteSimulation*>(made.get());
    if (!sim) {
        err << "--village-report needs a village-commute version, and a city with at least 3 buildings\n";
        return 2;
    }
    const Walkers& walkers = sim->walkers();
    const NavStats& stats = *sim->navStats();
    std::uint32_t most = 0;
    std::uint64_t stuckTicks = 0;
    while (sim->tick() < o.ticks && stats.arrivals < sim->agentCount()) {
        sim->step();
        most = std::max(most, walkers.groundCount());
        stuckTicks += std::uint64_t{walkers.stuck().size()} * village::kProgressTicks;
    }

    std::vector<double> minutes;
    for (const NavStats::Trip& t : stats.trips) minutes.push_back(static_cast<double>(t.ticks) / kTicksPerMinute);
    std::sort(minutes.begin(), minutes.end());
    const auto quantile = [&](double q) { return minutes.empty() ? 0.0 : minutes[static_cast<std::size_t>(q * static_cast<double>(minutes.size() - 1))]; };
    const auto longestWait = stats.waits.empty() ? 0u : *std::max_element(stats.waits.begin(), stats.waits.end());
    const double ground = static_cast<double>(std::max<std::uint64_t>(1, walkers.groundTicks()));
    std::vector<AgentSnapshot> state;
    sim->snapshot(state);

    std::ostringstream row;
    row << o.impl << ',' << sim->agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ','
        << static_cast<double>(sim->tick()) / kTicksPerMinute << ',' << stats.arrivals << ',' << most << ','
        << static_cast<double>(stuckTicks) / ground << ',' << static_cast<double>(walkers.squeezedTicks()) / ground << ','
        << quantile(0.5) << ',' << quantile(0.99) << ',' << longestWait << ',' << std::hex << std::setw(16) << std::setfill('0')
        << fingerprint(state);
    const char* header = "impl,agents,seed,threads,end_minute,arrivals,most_on_ground,blocked_share,squeezed_share,"
                         "trip_minutes_p50,trip_minutes_p99,longest_path_wait_ticks,final_fingerprint";
    out << header << '\n' << row.str() << '\n';
    if (!o.summaryCsv.empty()) {
        const auto parent = std::filesystem::path(o.summaryCsv).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
        std::ofstream f(o.summaryCsv, std::ios::app);
        if (!f) {
            err << "cannot write " << o.summaryCsv << '\n';
            return 2;
        }
        if (fresh) f << header << '\n';
        f << row.str() << '\n';
    }
    return 0;
}

} // namespace throng
