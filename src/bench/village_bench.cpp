#include "bench/bench.h"
#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"
#include "sim/nav/city.h"
#include "sim/village/village_commute.h"
#include "sim/village/village_sim.h"

#include <algorithm>
#include <array>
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

// The day for tools/village_video.py. Header: people, width, height, cell size, then the role of every cell (0 street, 1 square,
// 2 home, 3 workshop, 4 tavern; + 128 on walls). Then for every frame and person: x and y in 1/65535 of the side, and the action,
// + 256 once there.
class DayRecorder {
public:
    bool open(const std::string& path, const village::VillageSimulation& sim) {
        const auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        file_.open(path, std::ios::binary);
        const NavGrid& map = sim.village().grid;
        const std::uint32_t header[3] = {sim.agentCount(), map.width, map.height};
        file_.write(reinterpret_cast<const char*>(header), sizeof header);
        file_.write(reinterpret_cast<const char*>(&map.cellSize), sizeof map.cellSize);
        std::vector<std::uint8_t> roles(map.blocked.size());
        for (std::uint32_t cell = 0; cell < roles.size(); ++cell) {
            for (const village::Building& b : sim.village().buildings)
                if (map.cellX(cell) - b.x < city::kBlock && map.cellY(cell) - b.y < city::kBlock)
                    roles[cell] = static_cast<std::uint8_t>(1 + static_cast<std::uint32_t>(b.role));
            if (map.blocked[cell]) roles[cell] |= 128;
        }
        file_.write(reinterpret_cast<const char*>(roles.data()), static_cast<std::streamsize>(roles.size()));
        return static_cast<bool>(file_);
    }
    void add(const village::VillageSimulation& sim) {
        frame_.clear();
        const float scale = 65535.0f / sim.worldSide();
        for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
            const Vec2 p = sim.walkers().position(id);
            frame_.push_back(static_cast<std::uint16_t>(std::clamp(p.x * scale, 0.0f, 65535.0f)));
            frame_.push_back(static_cast<std::uint16_t>(std::clamp(p.y * scale, 0.0f, 65535.0f)));
            frame_.push_back(static_cast<std::uint16_t>(static_cast<std::uint32_t>(sim.action(id)) + (sim.walkers().onGround(id) ? 0 : 256)));
        }
        file_.write(reinterpret_cast<const char*>(frame_.data()), static_cast<std::streamsize>(frame_.size() * sizeof frame_[0]));
    }

private:
    std::ofstream file_;
    std::vector<std::uint16_t> frame_;
};

// From 4:00 to 6:00 of the next day, counted from 6:00.
int reportDay(const Options& o, village::VillageSimulation& sim, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
    std::uint64_t conflicts = 0;
    std::uint32_t most = 0;
    DayRecorder recorder;
    if (!o.framesBin.empty() && !recorder.open(o.framesBin, sim)) {
        err << "cannot write " << o.framesBin << '\n';
        return 2;
    }
    while (sim.tick() < 26 * kHour) {
        if (sim.tick() == 2 * kHour) sim.startCount();
        if (!o.framesBin.empty() && sim.tick() >= 2 * kHour && (sim.tick() - 2 * kHour) % o.positionsEvery == 0) recorder.add(sim);
        sim.step();
        conflicts += !sim.reservations().check().empty();
        most = std::max(most, sim.walkers().groundCount());
    }
    sim.endCount();

    const double n = sim.agentCount();
    double asleep = 0, working = 0, eating = 0, meeting = 0, washing = 0, walking = 0, idle = 0, stuck = 0, dropped = 0, refused = 0;
    std::uint32_t starved = 0, slept = 0, worked = 0, washed = 0, longestStarving = 0;
    std::vector<double> presence;
    for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
        const DayLog& l = sim.log(id);
        asleep += l.asleep;
        working += l.working;
        eating += l.eating;
        meeting += l.meeting;
        washing += l.washing;
        walking += l.walking;
        idle += l.idle;
        stuck += l.stuck;
        dropped += l.dropped;
        refused += l.refused;
        longestStarving = std::max(longestStarving, l.longestStarving);
        starved += l.longestStarving > 3 * kHour;
        slept += l.asleep >= 6 * kHour;
        washed += l.washing >= 5 * kTicksPerMinute;
        presence.push_back(l.shift == 0 ? 1.0 : static_cast<double>(l.atWork) / l.shift);
        worked += presence.back() >= 0.8;
    }
    std::sort(presence.begin(), presence.end());
    const double awake = working + eating + meeting + washing + walking + idle;
    std::ostringstream row;
    row << o.impl << ',' << sim.agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << conflicts << ','
        << starved << ',' << static_cast<double>(longestStarving) / kHour << ',' << slept / n << ',' << worked / n << ',' << washed / n << ','
        << quantile(presence, 0.1) << ',' << stuck / awake << ',' << idle / awake << ',' << dropped / n << ',' << refused / n
        << ',' << asleep / n / kHour << ',' << working / n / kHour << ',' << eating / n / kHour << ',' << meeting / n / kHour << ',' << washing / n / kHour
        << ',' << walking / n / kHour << ',' << idle / n / kHour << ',' << most << ',' << longestWait(*sim.navStats()) << ','
        << std::hex << std::setw(16) << std::setfill('0') << sim.stateHash();
    return write(o, "impl,agents,seed,threads,conflict_ticks,starved_3h,longest_starving_h,slept_6h_share,worked_80_share,washed_share,"
                    "presence_p10,blocked_share,idle_share,dropped_per_person,refused_per_person,sleep_h,work_h,eat_h,meet_h,wash_h,"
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

int runVillageCost(const Options& o, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
    const auto sim = makeSimulation(o.impl, o.scenario, o.run);
    auto* day = dynamic_cast<VillageSimulation*>(sim.get());
    if (!day) {
        err << "--village-cost needs a village version that decides, and a city with at least 3 buildings\n";
        return 2;
    }
    while (day->tick() < 2 * kHour) day->step();

    std::vector<std::int64_t> tickNs(o.ticks), mindNs(o.ticks);
    std::vector<std::uint64_t> decisions{day->decisions()};
    std::vector<std::uint32_t> ground;
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        day->stepMinds();
        const std::int64_t between = nowNs();
        day->stepBodies();
        tickNs[t] = nowNs() - start;
        mindNs[t] = between - start;
        if ((t + 1) % kHour == 0 || t + 1 == o.ticks) {
            decisions.push_back(day->decisions());
            ground.push_back(day->walkers().groundCount());
        }
    }

    std::ostringstream rows;
    const auto row = [&](const std::string& hour, std::size_t begin, std::size_t end, std::uint64_t decided) {
        const TickStats tick = computeStats(std::span(tickNs).subspan(begin, end - begin));
        const TickStats mind = computeStats(std::span(mindNs).subspan(begin, end - begin));
        rows << o.impl << ',' << day->agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << hour
             << ',' << end - begin << ',' << tick.medianUs << ',' << tick.p99Us << ',' << tick.maxUs << ',' << mind.medianUs << ','
             << mind.p99Us << ',' << static_cast<double>(decided) / static_cast<double>(end - begin);
    };
    for (std::size_t h = 0; h < ground.size(); ++h) {
        const std::size_t begin = h * kHour, end = std::min<std::size_t>(begin + kHour, o.ticks);
        row(std::to_string((6 + h) % 24), begin, end, decisions[h + 1] - decisions[h]);
        rows << ',' << ground[h] << ",\n";
    }
    row("day", 0, o.ticks, decisions.back() - decisions.front());
    rows << ",," << std::hex << std::setw(16) << std::setfill('0') << day->stateHash();
    return write(o, "impl,agents,seed,threads,label,hour,ticks,tick_median_us,tick_p99_us,tick_max_us,minds_median_us,minds_p99_us,"
                    "decisions_per_tick,on_ground_at_end,final_state", rows.str(), out, err);
}

int runMindBench(const Options& o, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
    constexpr std::array kHours = {3u, 6u, 9u, 12u, 15u, 18u, 21u, 24u}; // since 4:00
    constexpr std::array kMinds = {MindKind::Random, MindKind::StateMachine, MindKind::BehaviorTree, MindKind::Utility};
    if (o.ticks < kHour) {
        err << "--mind-bench needs --ticks of at least an hour of the village (7200)\n";
        return 2;
    }
    constexpr std::uint32_t kBatch = 500; // situations: about 170 KB with their candidates, so they stay in the L2 cache
    constexpr int kRounds = 40;
    const auto sim = makeSimulation(o.impl, o.scenario, o.run);
    auto* day = dynamic_cast<VillageSimulation*>(sim.get());
    if (!day) {
        err << "--mind-bench needs a village version that decides, and a city with at least 3 buildings\n";
        return 2;
    }

    const std::uint32_t n = day->agentCount();
    std::vector<std::array<Candidate, kMaxCandidates>> rooms(n);
    std::vector<Situation> situations(n);
    std::uint64_t sink = 0;
    std::ostringstream rows;
    for (const std::uint32_t hour : kHours) {
        if ((hour - 2) * kHour > o.ticks) break;
        while (day->tick() < hour * kHour) day->step();
        const auto lookAt = [&](std::uint32_t begin, std::uint32_t end) {
            for (std::uint32_t id = begin; id < end; ++id) situations[id] = day->look(id, rooms[id]);
        };
        lookAt(0, n);
        double candidates = 0;
        for (const Situation& s : situations) candidates += static_cast<double>(s.candidates.size()) / n;

        // Building the situations of a batch brings it into the cache; then every architecture sees it, each round in another
        // order. A round goes over everyone, so the branch predictor cannot learn a batch by heart.
        std::array<std::vector<std::int64_t>, kMinds.size() + 1> ns; // by architecture, then the search for candidates
        for (int round = 0; round < kRounds; ++round) {
            std::array<std::int64_t, kMinds.size() + 1> sum{};
            for (std::uint32_t begin = 0; begin < n; begin += kBatch) {
                const std::uint32_t end = std::min(n, begin + kBatch);
                std::int64_t start = nowNs();
                lookAt(begin, end);
                sum.back() += nowNs() - start;
                for (std::size_t k = 0; k < kMinds.size(); ++k) {
                    const std::size_t m = (k + static_cast<std::size_t>(round)) % kMinds.size();
                    start = nowNs();
                    for (std::uint32_t id = begin; id < end; ++id) {
                        const Choice c = decide(kMinds[m], situations[id]);
                        sink += c.object + static_cast<std::uint32_t>(c.action);
                    }
                    sum[m] += nowNs() - start;
                }
            }
            for (std::size_t m = 0; m < sum.size(); ++m) ns[m].push_back(sum[m]);
        }
        for (std::size_t m = 0; m < ns.size(); ++m) {
            std::sort(ns[m].begin(), ns[m].end());
            rows << (rows.tellp() > 0 ? "\n" : "") << (m < kMinds.size() ? mindName(kMinds[m]) : "candidates") << ',' << n << ','
                 << o.scenario.seed << ',' << (4 + hour) % 24 << ',' << candidates << ','
                 << static_cast<double>(percentileNearestRank(ns[m], 50.0)) / n << ','
                 << static_cast<double>(ns[m].front()) / n;
        }
    }
    out << "choices " << sink << '\n'; // keeps them from being optimized away
    return write(o, "what,agents,seed,hour,candidates_mean,ns_median,ns_min", rows.str(), out, err);
}

} // namespace throng
