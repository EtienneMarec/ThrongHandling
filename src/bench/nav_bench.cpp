#include "bench/bench.h"

#include "core/clock.h"
#include "core/rng.h"
#include "core/stats.h"
#include "sim/common/steering.h"
#include "sim/nav/astar.h"
#include "sim/nav/city.h"
#include "sim/nav/flow_field.h"
#include "sim/nav/hpa.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <ostream>
#include <vector>

// Cost of one path request, alone (no agents): the city of the scenario's world, random start and goal cells (A*,
// HPA*) or random destinations (flow fields: one whole field per request). Every request runs to its end in one
// slice. Reports work units and time per request.

namespace throng {

namespace {

constexpr std::uint32_t kStream = steer::kNavBase + 900; // + 0 start, + 1 goal

std::uint32_t walkableCell(const NavGrid& g, std::uint64_t seed, std::uint32_t i, std::uint32_t stream) {
    for (std::uint32_t attempt = 0;; ++attempt) {
        const auto c = static_cast<std::uint32_t>(rng::bits(seed, i, attempt, stream) % g.blocked.size());
        if (g.walkable(c)) return c;
    }
}

struct Sample {
    std::int64_t ns;
    std::uint64_t work;
};

} // namespace

int runNavBench(const Options& o, std::ostream& out, std::ostream& err) {
    const std::string& method = o.navBench;
    if (method != "astar" && method != "hpa" && method != "flow") {
        err << "--nav-bench takes astar, hpa or flow\n";
        return 2;
    }
    const std::uint64_t seed = o.scenario.seed;
    const NavGrid grid = city::generate(o.scenario.worldSide(), seed);

    std::int64_t setupNs = 0;
    std::uint64_t setupWork = 0;
    std::unique_ptr<nav::HpaGraph> graph;
    if (method == "hpa") {
        const std::int64_t t0 = nowNs();
        graph = std::make_unique<nav::HpaGraph>(grid, o.hpaCluster);
        setupNs = nowNs() - t0;
        setupWork = graph->buildWork();
    }
    nav::AStar astar(grid);
    std::unique_ptr<nav::HpaSearch> hpa = graph ? std::make_unique<nav::HpaSearch>(*graph) : nullptr;
    nav::FlowFieldBuilder builder(grid);
    nav::FlowField field;

    std::uint32_t failed = 0;
    auto request = [&](std::uint32_t i) -> Sample {
        const std::uint32_t a = walkableCell(grid, seed, i, kStream), b = walkableCell(grid, seed, i, kStream + 1);
        std::uint64_t work = 0;
        const std::int64_t t0 = nowNs();
        bool found = true;
        if (method == "astar") {
            astar.begin(a, b);
            found = astar.run(0xFFFFFFFFu, work) == nav::AStar::Status::Found;
        } else if (method == "hpa") {
            hpa->begin(a, b);
            found = hpa->run(0xFFFFFFFFu, work) == nav::HpaSearch::Status::Found;
        } else {
            builder.begin(field, b);
            builder.run(0xFFFFFFFFu, work);
        }
        const std::int64_t ns = nowNs() - t0;
        failed += found ? 0 : 1;
        return {ns, work};
    };

    // Warm-up requests use their own ids (after the measured ones), so the measured set does not depend on it.
    for (std::uint32_t i = 0; i < o.warmup; ++i) request(o.requests + i);
    failed = 0;
    std::vector<Sample> samples;
    samples.reserve(o.requests);
    for (std::uint32_t i = 0; i < o.requests; ++i) samples.push_back(request(i));

    std::vector<std::int64_t> ns, work;
    std::uint64_t totalWork = 0;
    std::int64_t totalNs = 0;
    for (const Sample& s : samples) {
        ns.push_back(s.ns);
        work.push_back(static_cast<std::int64_t>(s.work));
        totalWork += s.work;
        totalNs += s.ns;
    }
    std::sort(ns.begin(), ns.end());
    std::sort(work.begin(), work.end());
    const double meanUs = samples.empty() ? 0.0 : static_cast<double>(totalNs) / 1000.0 / samples.size();
    const double nsPerUnit = totalWork == 0 ? 0.0 : static_cast<double>(totalNs) / static_cast<double>(totalWork);
    auto pct = [](const std::vector<std::int64_t>& v, double p) {
        return v.empty() ? 0 : percentileNearestRank(v, p);
    };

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
            f << "method,agents,side_cells,walkable_cells,seed,cluster,requests,failed,median_us,p99_us,mean_us,"
                 "median_work,p99_work,mean_work,ns_per_work,setup_ms,setup_work,label\n";
        }
        f << std::fixed << std::setprecision(3) << method << ',' << o.scenario.agentCount << ',' << grid.width << ','
          << grid.walkableCount() << ',' << seed << ',' << (method == "hpa" ? o.hpaCluster : 0) << ',' << o.requests
          << ',' << failed << ',' << pct(ns, 50) / 1000.0 << ',' << pct(ns, 99) / 1000.0 << ',' << meanUs << ','
          << pct(work, 50) << ',' << pct(work, 99) << ','
          << (samples.empty() ? 0.0 : static_cast<double>(totalWork) / samples.size()) << ',' << nsPerUnit << ','
          << setupNs / 1e6 << ',' << setupWork << ',' << o.label << '\n';
    }
    out << "nav-" << method << " agents=" << o.scenario.agentCount << " side_cells=" << grid.width
        << " requests=" << o.requests << " failed=" << failed << " median_us=" << pct(ns, 50) / 1000.0
        << " p99_us=" << pct(ns, 99) / 1000.0 << " mean_us=" << meanUs << " median_work=" << pct(work, 50)
        << " p99_work=" << pct(work, 99) << " ns_per_work=" << nsPerUnit << " setup_ms=" << setupNs / 1e6
        << " setup_work=" << setupWork << '\n';
    return failed == 0 ? 0 : 1;
}

} // namespace throng
