#include "bench/bench.h"

#include "bench/pacer.h"
#include "bench/scene_metrics.h"
#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"
#include "sim/common/job_system.h"
#include "sim/nav/city.h"
#include "sim/soa/soa_sim.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace throng {

namespace {

std::string hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
    return buf;
}

std::unique_ptr<Simulation> make(const std::string& impl, const Options& o, const RunOptions& run,
                                 std::ostream& err) {
    auto sim = makeSimulation(impl, o.scenario, run);
    if (!sim) {
        err << "unknown implementation or unsupported options: " << impl << " (threads=" << run.threads
            << "). Known:";
        for (std::string_view n : implementationNames()) err << ' ' << n;
        err << '\n';
    }
    return sim;
}

void ensureParentDir(const std::string& path) {
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
}

// One row per phase and thread that entered it; times in ns from the start of the tick. `firstPhase[t]` is the first phase of
// tick t, plus one last entry.
bool writeThreadTrace(const std::string& path, const JobSystem& jobs, const std::vector<std::size_t>& firstPhase,
                      const std::vector<std::int64_t>& tickStart, const std::vector<std::int64_t>& tickNs,
                      std::uint32_t firstTick) {
    ensureParentDir(path);
    std::ofstream f(path);
    if (!f) return false;
    f << "tick,tick_ns,phase,phase_begin,phase_end,worker,start,end,longest_task,tasks,cpu_start,cpu_end,slept\n";
    for (std::size_t t = 0; t < tickNs.size(); ++t) {
        for (std::size_t p = firstPhase[t]; p < firstPhase[t + 1]; ++p) {
            const PhaseTrace& phase = jobs.phaseTrace(p);
            for (std::uint32_t w = 0; w < jobs.threadCount(); ++w) {
                const WorkerSpan& s = jobs.workerSpan(p, w);
                if (!s.entered) continue;
                f << (firstTick + t) << ',' << tickNs[t] << ',' << (p - firstPhase[t]) << ','
                  << (phase.begin - tickStart[t]) << ',' << (phase.end - tickStart[t]) << ',' << w << ','
                  << (s.start - tickStart[t]) << ',' << (s.end - tickStart[t]) << ',' << s.longestTask << ','
                  << s.tasks << ',' << s.cpuStart << ',' << s.cpuEnd << ',' << (s.slept ? 1 : 0) << '\n';
            }
        }
    }
    return true;
}

} // namespace

int runBench(const Options& o, std::ostream& out, std::ostream& err) {
    auto sim = make(o.impl, o, o.run, err);
    if (!sim) return 2;

    Pacer pacer(o.pace);
    for (std::uint32_t t = 0; t < o.warmup; ++t) {
        pacer.wait();
        sim->step();
    }

    JobSystem* traced = nullptr;
    std::vector<std::size_t> firstPhase;
    std::vector<std::int64_t> tickStart;
    if (!o.threadTraceCsv.empty()) {
        traced = sim->jobSystem();
        if (!traced) {
            err << "--thread-trace needs a threaded version: --impl simd with --threads above 1\n";
            return 2;
        }
        constexpr std::size_t kMaxPhasesPerTick = 8;
        traced->startTrace(o.ticks * kMaxPhasesPerTick);
        firstPhase.assign(o.ticks + 1, 0);
        tickStart.assign(o.ticks, 0);
    }

    std::vector<std::int64_t> tickNs(o.ticks);
    std::vector<std::uint64_t> tickHash(o.ticks, 0);
    std::vector<bool> hashed(o.ticks, false);
    OverlapCounter overlaps, nearOverlaps;
    TileMap tiles;
    std::vector<AgentSnapshot> nearby;
    std::vector<AgentSnapshot> snap;
    const std::uint64_t testsBefore = sim->neighborTests();
    const NavStats* nav = sim->navStats();
    const NavStats navBefore = nav ? NavStats{nav->requests, nav->served, nav->work, nav->arrivals, nav->stuck, nav->replans, nav->setupWork,
                                   nav->queued, {}, {}, {}} : NavStats{};
    const std::size_t stuckCellsBefore = nav ? nav->stuckCells.size() : 0;
    const std::size_t tripsBefore = nav ? nav->trips.size() : 0;
    const std::size_t waitsBefore = nav ? nav->waits.size() : 0;

    // --frames-bin, read by tools/city_video.py. Header: agents, map width and height in cells (uint32), cell size
    // (float32), one byte per cell (1 = wall). Then x and y of every agent, by id, in 1/65535 of the map side (uint16).
    std::ofstream framesFile;
    std::vector<std::uint16_t> frame;
    if (!o.framesBin.empty()) {
        ensureParentDir(o.framesBin);
        framesFile.open(o.framesBin, std::ios::binary);
        const NavGrid& map = *sim->navGrid();
        const std::uint32_t header[3] = {sim->agentCount(), map.width, map.height};
        framesFile.write(reinterpret_cast<const char*>(header), sizeof header);
        framesFile.write(reinterpret_cast<const char*>(&map.cellSize), sizeof map.cellSize);
        framesFile.write(reinterpret_cast<const char*>(map.blocked.data()), static_cast<std::streamsize>(map.blocked.size()));
        if (!framesFile) {
            err << "cannot write " << o.framesBin << '\n';
            return 2;
        }
    }

    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        pacer.wait();
        const std::int64_t start = nowNs();
        sim->step();
        tickNs[t] = nowNs() - start;
        if (framesFile.is_open() && t % o.positionsEvery == 0) { // outside the timed region, but it empties the caches
            sim->snapshot(snap);
            frame.clear();
            const float scale = 65535.0f / sim->worldSide();
            for (const AgentSnapshot& a : snap) {
                frame.push_back(static_cast<std::uint16_t>(std::clamp(a.position.x * scale, 0.0f, 65535.0f)));
                frame.push_back(static_cast<std::uint16_t>(std::clamp(a.position.y * scale, 0.0f, 65535.0f)));
            }
            framesFile.write(reinterpret_cast<const char*>(frame.data()), static_cast<std::streamsize>(frame.size() * sizeof frame[0]));
        }
        if (traced) {
            tickStart[t] = start;
            firstPhase[t + 1] = traced->tracedPhases();
        }

        if (o.overlapEvery != 0 && t % o.overlapEvery == 0) {
            sim->snapshot(snap);
            overlaps.add(snap, sim->worldSide());
            const Vec2 middle{sim->worldSide() * 0.5f, sim->worldSide() * 0.5f};
            nearby.clear();
            for (const AgentSnapshot& a : snap)
                if (lengthSquared(a.position - middle) < o.nearRadius * o.nearRadius) nearby.push_back(a);
            nearOverlaps.add(nearby, sim->worldSide());
            if (!o.tilesCsv.empty()) tiles.add(snap, sim->worldSide());
        }
        // Outside the timed region. Hashing walks the whole state, which changes what is in the
        // caches for the next tick, so timing runs use --hash-every 0 (see docs/measurement.md).
        if (o.hashEvery != 0 && (t % o.hashEvery == 0 || t + 1 == o.ticks)) {
            sim->snapshot(snap);
            tickHash[t] = fingerprint(snap);
            hashed[t] = true;
        }
    }

    const double testsPerAgentTick =
        o.ticks == 0 || o.scenario.agentCount == 0
            ? 0.0
            : static_cast<double>(sim->neighborTests() - testsBefore) / o.ticks / o.scenario.agentCount;
    sim->snapshot(snap);
    const std::uint64_t finalHash = fingerprint(snap);
    const TickStats s = computeStats(tickNs);

    // Step 5: the path service over the measured ticks. Waits of the routes served in that window, in ticks.
    std::string navCsv = ",,,,,,,,,,,";
    std::string navText;
    if (nav) {
        std::vector<std::uint32_t> waits(nav->waits.begin() + static_cast<std::ptrdiff_t>(waitsBefore),
                                         nav->waits.end());
        std::sort(waits.begin(), waits.end());
        auto pct = [&](double q) -> std::uint32_t {
            if (waits.empty()) return 0;
            return waits[static_cast<std::size_t>(q * static_cast<double>(waits.size() - 1) + 0.5)];
        };
        // Routes given up near a door, which is where opposite flows meet in a narrow place.
        constexpr float kNearDoor = 5.0f; // m
        const std::vector<Vec2> doors = city::doorCenters(*sim->navGrid());
        const auto nearDoor = std::count_if(
            nav->stuckCells.begin() + static_cast<std::ptrdiff_t>(stuckCellsBefore), nav->stuckCells.end(), [&](std::uint32_t cell) {
                const Vec2 p = sim->navGrid()->center(cell);
                return std::any_of(doors.begin(), doors.end(),
                                   [&](Vec2 d) { return lengthSquared(d - p) < kNearDoor * kNearDoor; });
            });
        std::ostringstream c, t;
        c << ',' << (nav->requests - navBefore.requests) << ',' << (nav->served - navBefore.served) << ','
          << static_cast<double>(nav->work - navBefore.work) / o.ticks << ',' << pct(0.5) << ',' << pct(0.99) << ','
          << (waits.empty() ? 0 : waits.back()) << ',' << nav->queued << ',' << (nav->stuck - navBefore.stuck) << ','
          << (nav->replans - navBefore.replans) << ',' << nav->setupWork << ',' << (nav->arrivals - navBefore.arrivals) << ','
          << nearDoor;
        t << " path_requests=" << (nav->requests - navBefore.requests) << " served=" << (nav->served - navBefore.served)
          << " work_per_tick=" << static_cast<double>(nav->work - navBefore.work) / o.ticks
          << " wait_ticks_p50=" << pct(0.5) << " p99=" << pct(0.99) << " max=" << (waits.empty() ? 0 : waits.back())
          << " queued=" << nav->queued << " stuck=" << (nav->stuck - navBefore.stuck)
          << " replans=" << (nav->replans - navBefore.replans) << " setup_work=" << nav->setupWork
          << " arrivals=" << (nav->arrivals - navBefore.arrivals) << " stuck_near_door=" << nearDoor;
        navCsv = c.str();
        navText = t.str();
    }

    if (traced && !writeThreadTrace(o.threadTraceCsv, *traced, firstPhase, tickStart, tickNs, o.warmup + 1)) {
        err << "cannot write " << o.threadTraceCsv << '\n';
        return 2;
    }

    if (!o.tilesCsv.empty()) {
        ensureParentDir(o.tilesCsv);
        std::ofstream f(o.tilesCsv);
        if (!f) {
            err << "cannot write " << o.tilesCsv << '\n';
            return 2;
        }
        f << "x,y,agents\n";
        for (std::uint32_t y = 0; y < tiles.width(); ++y)
            for (std::uint32_t x = 0; x < tiles.width(); ++x) f << x << ',' << y << ',' << tiles.mean(x, y) << '\n';
    }

    if (!o.ticksCsv.empty()) {
        ensureParentDir(o.ticksCsv);
        std::ofstream f(o.ticksCsv);
        if (!f) {
            err << "cannot write " << o.ticksCsv << '\n';
            return 2;
        }
        f << "tick,ns,fingerprint\n";
        for (std::uint32_t t = 0; t < o.ticks; ++t) {
            f << (o.warmup + t + 1) << ',' << tickNs[t] << ',' << (hashed[t] ? hex64(tickHash[t]) : "") << '\n';
        }
    }

    if (!o.summaryCsv.empty()) {
        ensureParentDir(o.summaryCsv);
        const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
        std::ofstream f(o.summaryCsv, std::ios::app);
        if (!f) {
            err << "cannot write " << o.summaryCsv << '\n';
            return 2;
        }
        if (fresh) {
            f << "impl,agents,threads,seed,density,warmup,ticks,median_us,p95_us,p99_us,max_us,mean_us,"
                 "final_tick,final_fingerprint,label,tests_per_agent_tick,path_requests,path_served,"
                 "path_work_per_tick,wait_ticks_p50,wait_ticks_p99,wait_ticks_max,path_queued_end,stuck,replans,setup_work,arrivals,stuck_near_door,overlaps_per_agent_tick,overlap_depth_p99_m,"
                 "near_overlaps_per_agent_tick,near_overlap_depth_p99_m,trip_speed_p50\n";
        }
        std::string label = o.label;
        for (char& c : label) {
            if (c == ',' || c == '\n' || c == '\r') c = ' ';
        }
        f << std::fixed << std::setprecision(3);
        f << o.impl << ',' << o.scenario.agentCount << ',' << o.run.threads << ',' << o.scenario.seed << ','
          << o.scenario.density << ',' << o.warmup << ',' << o.ticks << ',' << s.medianUs << ',' << s.p95Us << ','
          << s.p99Us << ',' << s.maxUs << ',' << s.meanUs << ',' << sim->tick() << ',' << hex64(finalHash) << ','
          << label << ',' << testsPerAgentTick << navCsv << ',';
        if (o.overlapEvery != 0) f << overlaps.perAgentTick() << ',' << std::setprecision(4) << overlaps.depthP99();
        else f << ',';
        f << ',';
        if (o.overlapEvery != 0) f << nearOverlaps.perAgentTick() << ',' << nearOverlaps.depthP99();
        else f << ',';
        f << ',';
        // Straight-line meters per second of the routes walked to their end.
        if (nav && nav->trips.size() > tripsBefore) {
            std::vector<double> speeds;
            for (std::size_t i = tripsBefore; i < nav->trips.size(); ++i)
                speeds.push_back(nav->trips[i].meters / (std::max(1u, nav->trips[i].ticks) * static_cast<double>(kDt)));
            std::nth_element(speeds.begin(), speeds.begin() + static_cast<std::ptrdiff_t>(speeds.size() / 2), speeds.end());
            f << speeds[speeds.size() / 2];
        }
        f << '\n';
    }

    out << o.impl << " agents=" << o.scenario.agentCount << " threads=" << o.run.threads
        << " seed=" << o.scenario.seed << " ticks=" << o.ticks << " median_us=" << s.medianUs
        << " p95_us=" << s.p95Us << " p99_us=" << s.p99Us << " max_us=" << s.maxUs
        << " tests_per_agent=" << testsPerAgentTick << " final_tick=" << sim->tick()
        << " fingerprint=" << hex64(finalHash) << navText << '\n';
    return 0;
}

int runCompare(const Options& o, std::ostream& out, std::ostream& err) {
    auto a = make(o.impl, o, o.run, err);
    auto b = make(o.compareWith, o, o.runB, err);
    if (!a || !b) return 2;

    std::vector<AgentSnapshot> sa, sb;
    const std::uint32_t total = o.warmup + o.ticks;
    for (std::uint32_t t = 0; t <= total; ++t) {
        if (t > 0) {
            a->step();
            b->step();
        }
        a->snapshot(sa);
        b->snapshot(sb);
        const Divergence d = firstDifference(sa, sb);
        if (d.found) {
            out << "DIVERGED at tick " << t << ": index " << d.index << ", agent " << d.agentId << ", " << d.field
                << ' ' << o.impl << '=' << d.valueA << ' ' << o.compareWith << '=' << d.valueB << '\n';
            return 1;
        }
    }
    out << "IDENTICAL " << o.impl << " vs " << o.compareWith << " over " << total
        << " ticks, fingerprint=" << hex64(fingerprint(sa)) << '\n';
    return 0;
}

int runPhases(const Options& o, std::ostream& out, std::ostream& err) {
    auto sim = make(o.impl, o, o.run, err);
    if (!sim) return 2;
    auto* soa = dynamic_cast<SoaSimulation*>(sim.get());
    if (!soa) {
        err << "--phases supports --impl soa only\n";
        return 2;
    }
    for (std::uint32_t t = 0; t < o.warmup; ++t) sim->step();

    // Fused and phase-split ticks alternate, so both see the same machine conditions.
    std::vector<std::int64_t> fused, phased, sort, gather, search, sum, integrate, draws, tests;
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        if (t % 2 == 0) {
            const std::int64_t start = nowNs();
            sim->step();
            fused.push_back(nowNs() - start);
        } else {
            draws.push_back(soa->timeWanderDraws());
            const SoaSimulation::PhaseNs p = soa->stepPhased();
            sort.push_back(p.sort);
            gather.push_back(p.gather);
            search.push_back(p.search);
            sum.push_back(p.sum);
            integrate.push_back(p.integrate);
            phased.push_back(p.sort + p.gather + p.search + p.sum + p.integrate);
            tests.push_back(soa->timeDistanceTestsOnly()); // same grid and sorted positions as this tick
        }
    }
    if (fused.empty() || phased.empty()) {
        err << "--phases needs at least 2 ticks\n";
        return 2;
    }

    const double n = o.scenario.agentCount;
    const double phasedMedian = computeStats(phased).medianUs;
    struct Row {
        const char* name;
        const std::vector<std::int64_t>* ns;
    };
    const Row rows[] = {{"fused_tick", &fused},  {"phased_tick", &phased}, {"sort", &sort},
                        {"gather", &gather},     {"search", &search},      {"sum", &sum},
                        {"integrate", &integrate}, {"wander_draws_probe", &draws},
                        {"distance_tests_probe", &tests}};

    std::ofstream csv;
    if (!o.summaryCsv.empty()) {
        ensureParentDir(o.summaryCsv);
        const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
        csv.open(o.summaryCsv, std::ios::app);
        if (!csv) {
            err << "cannot write " << o.summaryCsv << '\n';
            return 2;
        }
        if (fresh) csv << "impl,agents,ticks_each,phase,median_us,p99_us,ns_per_agent,share_of_phased,label\n";
    }
    out << std::fixed << std::setprecision(1);
    out << "phases " << o.impl << " agents=" << o.scenario.agentCount << " ticks_each=" << phased.size() << '\n';
    for (const Row& r : rows) {
        const TickStats s = computeStats(*r.ns);
        const double nsPerAgent = n == 0 ? 0.0 : s.medianUs * 1000.0 / n;
        const double share = phasedMedian == 0 ? 0.0 : 100.0 * s.medianUs / phasedMedian;
        out << "  " << std::left << std::setw(20) << r.name << std::right << " median_us=" << std::setw(10)
            << s.medianUs << " ns_per_agent=" << std::setw(7) << nsPerAgent << " share=" << std::setw(5) << share
            << "%\n";
        if (csv) {
            csv << o.impl << ',' << o.scenario.agentCount << ',' << phased.size() << ',' << r.name << ','
                << s.medianUs << ',' << s.p99Us << ',' << nsPerAgent << ',' << share << ',' << o.label << '\n';
        }
    }
    return 0;
}

int runInterleave(const Options& o, std::ostream& out, std::ostream& err) {
    auto a = make(o.impl, o, o.run, err);
    auto b = make(o.interleaveWith, o, o.runB, err);
    if (!a || !b) return 2;

    for (std::uint32_t t = 0; t < o.warmup; ++t) {
        a->step();
        b->step();
    }
    std::vector<std::int64_t> ta(o.ticks), tb(o.ticks);
    std::vector<double> ratio(o.ticks);
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        std::int64_t start = nowNs();
        a->step();
        ta[t] = nowNs() - start;
        start = nowNs();
        b->step();
        tb[t] = nowNs() - start;
        ratio[t] = ta[t] == 0 ? 0.0 : static_cast<double>(tb[t]) / static_cast<double>(ta[t]);
    }
    std::sort(ratio.begin(), ratio.end());
    const double ratioMedian = ratio[(ratio.size() - 1) / 2];

    std::vector<AgentSnapshot> sa, sb;
    a->snapshot(sa);
    b->snapshot(sb);
    const std::uint64_t fa = fingerprint(sa), fb = fingerprint(sb);
    const TickStats s1 = computeStats(ta), s2 = computeStats(tb);
    const double n = o.scenario.agentCount;

    if (!o.summaryCsv.empty()) {
        ensureParentDir(o.summaryCsv);
        const bool fresh = !std::filesystem::exists(o.summaryCsv) || std::filesystem::file_size(o.summaryCsv) == 0;
        std::ofstream f(o.summaryCsv, std::ios::app);
        if (!f) {
            err << "cannot write " << o.summaryCsv << '\n';
            return 2;
        }
        if (fresh) {
            f << "impl_a,impl_b,threads_a,threads_b,agents,seed,warmup,ticks,median_us_a,median_us_b,p99_us_a,p99_us_b,ns_per_agent_a,"
                 "ns_per_agent_b,pair_ratio_median,same_fingerprint,label\n";
        }
        f << std::fixed << std::setprecision(3);
        f << o.impl << ',' << o.interleaveWith << ',' << o.run.threads << ',' << o.runB.threads << ','
          << o.scenario.agentCount << ',' << o.scenario.seed << ','
          << o.warmup << ',' << o.ticks << ',' << s1.medianUs << ',' << s2.medianUs << ',' << s1.p99Us << ','
          << s2.p99Us << ',' << s1.medianUs * 1000.0 / n << ',' << s2.medianUs * 1000.0 / n << ',' << ratioMedian
          << ',' << (fa == fb ? 1 : 0) << ',' << o.label << '\n';
    }

    out << std::fixed << std::setprecision(1);
    out << "interleave agents=" << o.scenario.agentCount << " ticks=" << o.ticks << " threads=" << o.run.threads
        << '/' << o.runB.threads << '\n';
    out << "  " << o.impl << ": median_us=" << s1.medianUs << " p99_us=" << s1.p99Us
        << " ns_per_agent=" << s1.medianUs * 1000.0 / n << '\n';
    out << "  " << o.interleaveWith << ": median_us=" << s2.medianUs << " p99_us=" << s2.p99Us
        << " ns_per_agent=" << s2.medianUs * 1000.0 / n << '\n';
    out << std::setprecision(3) << "  pair ratio " << o.interleaveWith << '/' << o.impl << " median=" << ratioMedian
        << (fa == fb ? "  same final fingerprint" : "  FINAL FINGERPRINTS DIFFER") << '\n';
    return fa == fb ? 0 : 1;
}

} // namespace throng
