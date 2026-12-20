#include "bench/bench.h"

#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <string>
#include <vector>

namespace throng {

namespace {

std::string hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
    return buf;
}

std::unique_ptr<Simulation> make(const std::string& impl, const Options& o, std::ostream& err) {
    auto sim = makeSimulation(impl, o.scenario, o.run);
    if (!sim) {
        err << "unknown implementation or unsupported options: " << impl << " (threads=" << o.run.threads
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

} // namespace

int runBench(const Options& o, std::ostream& out, std::ostream& err) {
    auto sim = make(o.impl, o, err);
    if (!sim) return 2;

    for (std::uint32_t t = 0; t < o.warmup; ++t) sim->step();

    std::vector<std::int64_t> tickNs(o.ticks);
    std::vector<std::uint64_t> tickHash(o.ticks, 0);
    std::vector<bool> hashed(o.ticks, false);
    std::vector<AgentSnapshot> snap;
    const std::uint64_t testsBefore = sim->neighborTests();

    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        sim->step();
        tickNs[t] = nowNs() - start;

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
                 "final_tick,final_fingerprint,label,tests_per_agent_tick\n";
        }
        std::string label = o.label;
        for (char& c : label) {
            if (c == ',' || c == '\n' || c == '\r') c = ' ';
        }
        f << std::fixed << std::setprecision(3);
        f << o.impl << ',' << o.scenario.agentCount << ',' << o.run.threads << ',' << o.scenario.seed << ','
          << o.scenario.density << ',' << o.warmup << ',' << o.ticks << ',' << s.medianUs << ',' << s.p95Us << ','
          << s.p99Us << ',' << s.maxUs << ',' << s.meanUs << ',' << sim->tick() << ',' << hex64(finalHash) << ','
          << label << ',' << testsPerAgentTick << '\n';
    }

    out << o.impl << " agents=" << o.scenario.agentCount << " threads=" << o.run.threads
        << " seed=" << o.scenario.seed << " ticks=" << o.ticks << " median_us=" << s.medianUs
        << " p95_us=" << s.p95Us << " p99_us=" << s.p99Us << " max_us=" << s.maxUs
        << " tests_per_agent=" << testsPerAgentTick << " final_tick=" << sim->tick()
        << " fingerprint=" << hex64(finalHash) << '\n';
    return 0;
}

int runCompare(const Options& o, std::ostream& out, std::ostream& err) {
    auto a = make(o.impl, o, err);
    auto b = make(o.compareWith, o, err);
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

} // namespace throng
