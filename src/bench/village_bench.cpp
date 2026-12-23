#include "bench/bench.h"
#include "bench/day_recorder.h"
#include "bench/talk_options.h"
#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"
#include "sim/village/village_commute.h"
#include "sim/village/village_sim.h"
#include "sim/village/world.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <optional>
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
    DayRecorder recorder;
    if (!o.framesBin.empty() && !recorder.open(o.framesBin, sim)) {
        err << "cannot write " << o.framesBin << '\n';
        return 2;
    }
    while (sim.tick() < 26 * kHour) {
        if (sim.tick() == 2 * kHour) sim.startCount();
        if (o.awayEvery > 0 && sim.tick() > 0 && sim.tick() % (o.awayEvery * kTicksPerMinute) == 0) sim.setAway(!sim.away());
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
    std::array<std::vector<double>, 6> hours; // of each person: asleep, at work, eating, with others, washing, walking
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
        for (std::size_t k = 0; const std::uint32_t ticks : {l.asleep, l.working, l.eating, l.meeting, l.washing, l.walking})
            hours[k++].push_back(static_cast<double>(ticks) / kHour);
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
        << ',' << walking / n / kHour << ',' << idle / n / kHour << ',' << most << ',' << longestWait(*sim.navStats());
    for (auto& of : hours) {
        std::sort(of.begin(), of.end());
        row << ',' << quantile(of, 0.5);
    }
    row << ',' << std::hex << std::setw(16) << std::setfill('0') << sim.stateHash();
    return write(o, "impl,agents,seed,threads,conflict_ticks,starved_3h,longest_starving_h,slept_6h_share,worked_80_share,washed_share,"
                    "presence_p10,blocked_share,idle_share,dropped_per_person,refused_per_person,sleep_h,work_h,eat_h,meet_h,wash_h,"
                    "walk_h,idle_h,most_on_ground,longest_path_wait_ticks,sleep_p50_h,work_p50_h,eat_p50_h,meet_p50_h,wash_p50_h,walk_p50_h,final_state", row.str(), out, err);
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
    std::optional<Talk> talk; // --talk: a part of the tick like the others
    if (o.talk) talk.emplace(*day, parseTalkBook(villageTalkText()), o.scenario.seed, talkOptions(o));
    while (day->tick() < 2 * kHour) {
        day->step();
        if (talk) talk->step();
    }

    std::vector<std::int64_t> tickNs(o.ticks), mindNs(o.ticks), talkNs(o.ticks);
    std::uint64_t said = 0;
    std::vector<std::uint64_t> lines{0};
    std::vector<std::uint64_t> decisions{day->decisions()};
    std::vector<std::uint32_t> ground;
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        day->stepMinds();
        const std::int64_t between = nowNs();
        day->stepBodies();
        const std::int64_t bodies = nowNs();
        if (talk) talk->step();
        const std::int64_t end = nowNs();
        tickNs[t] = end - start;
        mindNs[t] = between - start;
        talkNs[t] = end - bodies;
        if (talk) said += talk->lines().size();
        if ((t + 1) % kHour == 0 || t + 1 == o.ticks) {
            decisions.push_back(day->decisions());
            lines.push_back(said);
            ground.push_back(day->walkers().groundCount());
        }
    }

    std::ostringstream rows;
    const auto row = [&](const std::string& hour, std::size_t begin, std::size_t end, std::uint64_t decided, std::uint64_t spoken) {
        const TickStats tick = computeStats(std::span(tickNs).subspan(begin, end - begin));
        const TickStats mind = computeStats(std::span(mindNs).subspan(begin, end - begin));
        const TickStats talking = computeStats(std::span(talkNs).subspan(begin, end - begin));
        rows << o.impl << ',' << day->agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << hour
             << ',' << end - begin << ',' << tick.medianUs << ',' << tick.p99Us << ',' << tick.maxUs << ',' << mind.medianUs << ','
             << mind.p99Us << ',' << static_cast<double>(decided) / static_cast<double>(end - begin) << ',' << talking.medianUs << ','
             << talking.p99Us << ',' << talking.maxUs << ',' << static_cast<double>(spoken) / static_cast<double>(end - begin);
    };
    for (std::size_t h = 0; h < ground.size(); ++h) {
        const std::size_t begin = h * kHour, end = std::min<std::size_t>(begin + kHour, o.ticks);
        row(std::to_string((6 + h) % 24), begin, end, decisions[h + 1] - decisions[h], lines[h + 1] - lines[h]);
        rows << ',' << ground[h] << ",,\n";
    }
    row("day", 0, o.ticks, decisions.back() - decisions.front(), said);
    rows << ",," << std::hex << std::setw(16) << std::setfill('0') << day->stateHash() << ',';
    if (talk) rows << std::setw(16) << talk->stateHash();
    return write(o, "impl,agents,seed,threads,label,hour,ticks,tick_median_us,tick_p99_us,tick_max_us,minds_median_us,minds_p99_us,"
                    "decisions_per_tick,talk_median_us,talk_p99_us,talk_max_us,lines_per_tick,on_ground_at_end,final_state,talk_state", rows.str(), out, err);
}

namespace {

// Track C2. A day from 4:00, saved at six moments; then, for each of them, a new world loads the file, on another number of threads,
// and goes on to the end of the day. The states are compared at every tick for kCloseTicks, then every 10 minutes of the village.
int runWorldSaves(const Options& o, village::MindKind mind, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::uint32_t kHour = 60 * kTicksPerMinute, kDay = 24 * kHour, kCloseTicks = 1000, kOften = 10 * kTicksPerMinute;
    constexpr int kTimes = 5; // saves and loads timed; the median is kept
    struct Moment {
        std::string name;
        std::uint32_t tick;
        std::vector<std::uint8_t> bytes;
        std::size_t mapBytes = 0;
        double saveMs = 0;
        bool unchanged = false; // by saving
    };
    const auto median = [](std::vector<double> v) {
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    };
    const auto milliseconds = [](std::int64_t ns) { return static_cast<double>(ns) / 1e6; };
    const auto make = [&](std::uint32_t threads) {
        RunOptions run = o.run;
        run.threads = threads;
        return std::make_unique<World>(o.world, o.scenario, run, mind, o.playerSpeed);
    };

    std::vector<Moment> moments;
    std::vector<std::uint64_t> states(kDay + 1, 0); // by tick, where they are compared
    const auto compared = [&](std::uint32_t tick) {
        return tick % kOften == 0 || tick == kDay || std::any_of(moments.begin(), moments.end(), [&](const Moment& m) { return tick >= m.tick && tick <= m.tick + kCloseTicks; });
    };
    auto world = make(o.run.threads);
    const auto save = [&](const char* name) {
        Moment m{name, world->tick(), {}, 0, 0, false};
        const std::uint64_t before = world->stateHash();
        std::vector<double> times;
        for (int k = 0; k < kTimes; ++k) {
            const std::int64_t start = nowNs();
            m.bytes = world->save(&m.mapBytes);
            times.push_back(milliseconds(nowNs() - start));
        }
        m.saveMs = median(times);
        m.unchanged = world->stateHash() == before;
        states[m.tick] = before;
        moments.push_back(std::move(m));
    };
    bool changeSoon = false, changed = false;
    while (world->tick() < kDay) {
        const std::uint32_t tick = world->tick();
        if (tick == 1 * kHour) save("night (5:00)");
        if (tick == 4 * kHour) save("to work (8:00)");
        if (tick == 8 * kHour) save("noon (12:00)");
        if (tick == 15 * kHour) save("evening (19:00)");
        if (changed) save("just after a change");
        changed = false;
        if (!changeSoon && tick >= 10 * kHour) {
            for (std::uint32_t v = 0; v < world->villageCount(); ++v) changeSoon = changeSoon || (world->village(v).away() && world->distance(v) < kNearDistance);
            changed = changeSoon;
            if (changed) save("just before a change");
        }
        const std::uint32_t changes = world->switchVillages();
        if (changed && changes == 0) {
            err << "no village changed at tick " << tick << '\n';
            return 2;
        }
        world->step();
        if (compared(world->tick())) states[world->tick()] = world->stateHash();
    }
    world.reset();

    std::ostringstream rows;
    bool all = true;
    for (std::size_t k = 0; k < moments.size(); ++k) {
        const Moment& m = moments[k];
        const std::uint32_t threads = k % 2 == 0 ? std::max(1u, o.run.threads / 2) : o.run.threads;
        std::vector<double> writes, reads, loads;
        auto copy = make(threads);
        bool same = true;
        for (int time = 0; time < kTimes; ++time) {
            const std::int64_t start = nowNs();
            {
                std::ofstream file(o.worldSaves, std::ios::binary);
                file.write(reinterpret_cast<const char*>(m.bytes.data()), static_cast<std::streamsize>(m.bytes.size()));
                if (!file.flush()) {
                    err << "cannot write " << o.worldSaves << '\n';
                    return 2;
                }
            }
            const std::int64_t written = nowNs();
            std::vector<std::uint8_t> bytes(m.bytes.size());
            std::ifstream(o.worldSaves, std::ios::binary).read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            const std::int64_t read = nowNs();
            copy->load(bytes);
            loads.push_back(milliseconds(nowNs() - read));
            writes.push_back(milliseconds(written - start));
            reads.push_back(milliseconds(read - written));
            same = same && bytes == m.bytes;
        }
        same = same && copy->save() == m.bytes;
        std::uint32_t ticks = 0, different = 0;
        while (copy->tick() < kDay) {
            copy->switchVillages();
            copy->step();
            if (!compared(copy->tick())) continue;
            ++ticks;
            different += copy->stateHash() != states[copy->tick()];
        }
        all = all && same && m.unchanged && different == 0;
        const double people = static_cast<double>(o.world) * o.scenario.agentCount;
        rows << m.name << ',' << m.tick << ',' << o.world << ',' << o.scenario.agentCount << ',' << o.scenario.seed << ',' << o.run.threads << ',' << threads << ',' << m.bytes.size()
             << ',' << m.mapBytes << ',' << static_cast<double>(m.bytes.size() - m.mapBytes) / people << ',' << m.saveMs << ',' << median(writes) << ',' << median(reads) << ','
             << median(loads) << ',' << m.unchanged << ',' << same << ',' << ticks << ',' << different << ',' << std::hex << std::setw(16) << std::setfill('0') << copy->stateHash()
             << std::dec << std::setfill(' ') << (k + 1 < moments.size() ? "\n" : "");
    }
    const int code = write(o, "moment,tick,villages,agents_each,seed,threads,threads_after,bytes,map_bytes,bytes_per_person,save_ms,file_write_ms,file_read_ms,load_ms,"
                              "unchanged_by_saving,same_bytes_again,ticks_compared,ticks_different,final_state", rows.str(), out, err);
    return code != 0 ? code : all ? 0 : 1;
}

} // namespace

int runWorld(const Options& o, std::ostream& out, std::ostream& err) {
    using namespace village;
    std::optional<World> world;
    for (const MindKind mind : {MindKind::Random, MindKind::StateMachine, MindKind::BehaviorTree, MindKind::Utility}) {
        if (o.impl != mindName(mind)) continue;
        try {
            if (!o.worldSaves.empty()) return runWorldSaves(o, mind, out, err);
            world.emplace(o.world, o.scenario, o.run, mind, o.playerSpeed, o.worldBodies);
        } catch (const std::invalid_argument&) {
        }
    }
    if (!world) {
        err << "--world needs a village version that decides, and a city with at least 3 buildings\n";
        return 2;
    }
    while (world->tick() < 120 * kTicksPerMinute) {
        world->switchVillages();
        world->step();
    }

    std::vector<std::int64_t> tickNs(o.ticks), switchNs, whole; // whole: ticks where a village has changed
    std::uint32_t near = 0, toNear = 0;
    std::int64_t slowestToNear = 0, slowestToFar = 0;
    std::vector<std::uint32_t> without; // ticks with every village away
    std::vector<std::int64_t> awayNs;
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        const std::uint32_t changed = world->switchVillages();
        const std::int64_t between = nowNs();
        world->step();
        const std::int64_t end = nowNs();
        tickNs[t] = end - start;
        std::uint32_t bodies = 0;
        for (std::uint32_t v = 0; v < world->villageCount(); ++v) bodies += !world->village(v).away();
        if (changed > 0) {
            switchNs.push_back(between - start);
            whole.push_back(end - start);
            const bool came = bodies > near;
            toNear += came;
            std::int64_t& slowest = came ? slowestToNear : slowestToFar;
            slowest = std::max(slowest, between - start);
        }
        near = bodies;
        if (bodies == 0) awayNs.push_back(end - start);
    }
    std::uint64_t decisions = 0;
    for (std::uint32_t v = 0; v < world->villageCount(); ++v) decisions += world->village(v).decisions();
    const TickStats tick = computeStats(tickNs);
    const TickStats away = awayNs.empty() ? TickStats{} : computeStats(awayNs);
    const TickStats change = switchNs.empty() ? TickStats{} : computeStats(switchNs);
    const TickStats changeTick = whole.empty() ? TickStats{} : computeStats(whole);
    std::ostringstream row;
    row << o.impl << ',' << o.world << ',' << o.scenario.agentCount << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ','
        << o.run.awayDecisionTicks << ',' << o.playerSpeed << ',' << o.ticks << ',' << tick.medianUs << ',' << tick.p99Us << ',' << tick.maxUs
        << ',' << awayNs.size() << ',' << away.medianUs << ',' << away.p99Us << ',' << switchNs.size() << ',' << toNear << ','
        << change.medianUs << ',' << static_cast<double>(slowestToNear) / 1000.0 << ',' << static_cast<double>(slowestToFar) / 1000.0 << ','
        << changeTick.medianUs << ',' << changeTick.maxUs << ',' << decisions << ',' << std::hex << std::setw(16) << std::setfill('0') << world->stateHash();
    return write(o, "impl,villages,agents_each,seed,threads,label,away_decision_ticks,player_speed,ticks,tick_median_us,tick_p99_us,tick_max_us,"
                    "ticks_all_away,all_away_median_us,all_away_p99_us,switches,to_near,switch_median_us,to_near_max_us,to_far_max_us,"
                    "switch_tick_median_us,switch_tick_max_us,decisions,final_state", row.str(), out, err);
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
