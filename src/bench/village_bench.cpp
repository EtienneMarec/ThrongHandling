#include "bench/bench.h"
#include "core/fingerprint.h"
#include "sim/village/village_commute.h"
#include "sim/village/village_sim.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>

namespace throng {

namespace {

double quantile(const std::vector<double>& sorted, double q) {
    return sorted.empty() ? 0.0 : sorted[static_cast<std::size_t>(q * static_cast<double>(sorted.size() - 1))];
}

std::uint32_t longestWait(const NavStats& stats) {
    return stats.waits.empty() ? 0u : *std::max_element(stats.waits.begin(), stats.waits.end());
}

int write(const Options& o, const std::string& header, const std::string& row, std::ostream& out, std::ostream& err) {
    out << header << '\n' << row << '\n';
    if (o.summaryCsv.empty()) return 0;
    const auto parent = std::filesystem::path(o.summaryCsv).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
    std::ofstream f(o.summaryCsv, std::ios::app);
    if (!f) {
        err << "cannot write " << o.summaryCsv << '\n';
        return 2;
    }
    if (fresh) f << header << '\n';
    f << row << '\n';
    return 0;
}

int reportCommute(const Options& o, village::CommuteSimulation& sim, std::ostream& out, std::ostream& err) {
    using namespace village;
    const Walkers& walkers = sim.walkers();
    const NavStats& stats = *sim.navStats();
    std::uint32_t most = 0;
    std::uint64_t stuckTicks = 0;
    while (sim.tick() < o.ticks && stats.arrivals < sim.agentCount()) {
        sim.step();
        most = std::max(most, walkers.groundCount());
        stuckTicks += std::uint64_t{walkers.stuck().size()} * village::kProgressTicks;
    }
    std::vector<double> minutes;
    for (const NavStats::Trip& t : stats.trips) minutes.push_back(static_cast<double>(t.ticks) / kTicksPerMinute);
    std::sort(minutes.begin(), minutes.end());
    const double ground = static_cast<double>(std::max<std::uint64_t>(1, walkers.groundTicks()));
    std::vector<AgentSnapshot> state;
    sim.snapshot(state);

    std::ostringstream row;
    row << o.impl << ',' << sim.agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ','
        << static_cast<double>(sim.tick()) / kTicksPerMinute << ',' << stats.arrivals << ',' << most << ','
        << static_cast<double>(stuckTicks) / ground << ',' << static_cast<double>(walkers.squeezedTicks()) / ground << ','
        << quantile(minutes, 0.5) << ',' << quantile(minutes, 0.99) << ',' << longestWait(stats) << ',' << std::hex
        << std::setw(16) << std::setfill('0') << fingerprint(state);
    return write(o, "impl,agents,seed,threads,end_minute,arrivals,most_on_ground,blocked_share,squeezed_share,"
                    "trip_minutes_p50,trip_minutes_p99,longest_path_wait_ticks,final_fingerprint", row.str(), out, err);
}

// From 4:00 to 6:00 of the next day, counted from 6:00.
int reportDay(const Options& o, village::VillageSimulation& sim, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
    std::uint64_t conflicts = 0;
    std::uint32_t most = 0;
    while (sim.tick() < 26 * kHour) {
        if (sim.tick() == 2 * kHour) sim.startCount();
        sim.step();
        conflicts += !sim.reservations().check().empty();
        most = std::max(most, sim.walkers().groundCount());
    }
    sim.endCount();

    const double n = sim.agentCount();
    double asleep = 0, working = 0, eating = 0, meeting = 0, walking = 0, idle = 0, stuck = 0, dropped = 0, refused = 0;
    std::uint32_t starved = 0, slept = 0, worked = 0, longestStarving = 0;
    std::vector<double> presence;
    for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
        const DayLog& l = sim.log(id);
        asleep += l.asleep;
        working += l.working;
        eating += l.eating;
        meeting += l.meeting;
        walking += l.walking;
        idle += l.idle;
        stuck += l.stuck;
        dropped += l.dropped;
        refused += l.refused;
        longestStarving = std::max(longestStarving, l.longestStarving);
        starved += l.longestStarving > 3 * kHour;
        slept += l.asleep >= 6 * kHour;
        presence.push_back(l.shift == 0 ? 1.0 : static_cast<double>(l.atWork) / l.shift);
        worked += presence.back() >= 0.8;
    }
    std::sort(presence.begin(), presence.end());
    const double awake = working + eating + meeting + walking + idle;
    std::ostringstream row;
    row << o.impl << ',' << sim.agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << conflicts << ','
        << starved << ',' << static_cast<double>(longestStarving) / kHour << ',' << slept / n << ',' << worked / n << ','
        << quantile(presence, 0.1) << ',' << stuck / awake << ',' << idle / awake << ',' << dropped / n << ',' << refused / n
        << ',' << asleep / n / kHour << ',' << working / n / kHour << ',' << eating / n / kHour << ',' << meeting / n / kHour
        << ',' << walking / n / kHour << ',' << idle / n / kHour << ',' << most << ',' << longestWait(*sim.navStats()) << ','
        << std::hex << std::setw(16) << std::setfill('0') << sim.stateHash();
    return write(o, "impl,agents,seed,threads,conflict_ticks,starved_3h,longest_starving_h,slept_6h_share,worked_80_share,"
                    "presence_p10,blocked_share,idle_share,dropped_per_person,refused_per_person,sleep_h,work_h,eat_h,meet_h,"
                    "walk_h,idle_h,most_on_ground,longest_path_wait_ticks,final_state", row.str(), out, err);
}

} // namespace

int runVillageReport(const Options& o, std::ostream& out, std::ostream& err) {
    const auto sim = makeSimulation(o.impl, o.scenario, o.run);
    if (auto* commute = dynamic_cast<village::CommuteSimulation*>(sim.get())) return reportCommute(o, *commute, out, err);
    if (auto* day = dynamic_cast<village::VillageSimulation*>(sim.get())) return reportDay(o, *day, out, err);
    err << "--village-report needs a village version, and a city with at least 3 buildings\n";
    return 2;
}

} // namespace throng
