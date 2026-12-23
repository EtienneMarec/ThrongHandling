#include "bench/bench.h"
#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"
#include "sim/city/stroll_sim.h"
#include "sim/nav/walls.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <vector>

namespace throng {

namespace {

constexpr float kSquare = 6.0f; // m, for the map of where people are
constexpr std::uint32_t kEvery = 30; // ticks between two looks at everybody

template <typename T>
double rank(std::vector<T> values, double percent) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const auto k = static_cast<std::size_t>(std::ceil(percent / 100.0 * static_cast<double>(values.size())));
    return static_cast<double>(values[std::min(values.size() - 1, k == 0 ? 0 : k - 1)]);
}

bool writeRows(const std::string& path, const std::string& header, const std::string& rows, bool append) {
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !append || !std::filesystem::exists(path);
    std::ofstream f(path, append ? std::ios::app : std::ios::trunc);
    if (fresh) f << header;
    f << rows;
    return static_cast<bool>(f);
}

} // namespace

int runStrollReport(const Options& o, std::ostream& out, std::ostream& err) {
    const auto how = strollNamed(o.impl);
    if (!how) {
        err << "--stroll-report needs a stroll- version\n";
        return 2;
    }
    StrollSimulation sim(o.scenario, o.run, *how, o.strollDraw);
    // Everybody asks for a path at the first tick: a larger budget at first, so that the line is that of an ordinary moment when measuring starts.
    sim.setPathBudget(10 * o.run.pathBudget);
    for (std::uint32_t t = 0; t < o.warmup; ++t) {
        if (t == o.warmup / 2) sim.setPathBudget(o.run.pathBudget);
        sim.step();
    }
    sim.setPathBudget(o.run.pathBudget);

    const NavStats before = *sim.navStats();
    const std::size_t tripsBefore = sim.detours().size();
    const auto side = static_cast<std::uint32_t>(sim.worldSide() / kSquare) + 1;
    std::vector<std::uint64_t> seen(std::size_t{side} * side, 0);
    std::vector<std::int64_t> planNs(o.ticks), tickNs(o.ticks);
    // --frames-bin: the header of bench.cpp, then for each person x, y (1/65535 of the side) and the one they walk with or behind (0x7FFF: nobody;
    // bit 15: they are together, a group).
    std::ofstream film;
    std::vector<std::uint16_t> frame;
    if (!o.framesBin.empty()) {
        const auto parent = std::filesystem::path(o.framesBin).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        film.open(o.framesBin, std::ios::binary);
        const NavGrid& map = *sim.navGrid();
        const std::uint32_t header[3] = {sim.agentCount(), map.width, map.height};
        film.write(reinterpret_cast<const char*>(header), sizeof header);
        film.write(reinterpret_cast<const char*>(&map.cellSize), sizeof map.cellSize);
        film.write(reinterpret_cast<const char*>(map.blocked.data()), static_cast<std::streamsize>(map.blocked.size()));
        if (!film || sim.agentCount() >= 0x7FFF) {
            err << "cannot write " << o.framesBin << ", or more than 32,766 people\n";
            return 2;
        }
    }
    std::uint64_t inWalls = 0, members = 0, close = 0, followers = 0, onHeels = 0, looks = 0;
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        sim.plan();
        const std::int64_t between = nowNs();
        sim.walk();
        const std::int64_t end = nowNs();
        planNs[t] = between - start;
        tickNs[t] = end - start;
        if (film.is_open() && t % o.positionsEvery == 0) {
            frame.clear();
            const float scale = 65535.0f / sim.worldSide();
            for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
                const Vec2 p = sim.position(id);
                const std::uint32_t leader = sim.leader(id);
                frame.push_back(static_cast<std::uint16_t>(std::clamp(p.x * scale, 0.0f, 65535.0f)));
                frame.push_back(static_cast<std::uint16_t>(std::clamp(p.y * scale, 0.0f, 65535.0f)));
                frame.push_back(static_cast<std::uint16_t>(leader == StrollSimulation::kNone ? 0x7FFFu : leader | (sim.isMember(id) ? 0x8000u : 0u)));
            }
            film.write(reinterpret_cast<const char*>(frame.data()), static_cast<std::streamsize>(frame.size() * sizeof frame[0]));
        }
        if (t % kEvery != 0) continue;
        for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
            const Vec2 p = sim.position(id);
            ++looks;
            ++seen[static_cast<std::size_t>(p.y / kSquare) * side + static_cast<std::size_t>(p.x / kSquare)];
            inWalls += !isOpen(*sim.navGrid(), p);
            const std::uint32_t leader = sim.leader(id);
            if (leader == StrollSimulation::kNone) continue;
            const float far2 = lengthSquared(sim.position(leader) - p);
            if (sim.isMember(id)) {
                ++members;
                close += far2 <= 25.0f;
            } else {
                ++followers;
                onHeels += far2 < 0.64f;
            }
        }
    }
    const NavStats& after = *sim.navStats();
    const std::vector<float> detours(sim.detours().begin() + static_cast<std::ptrdiff_t>(tripsBefore), sim.detours().end());
    const std::vector<std::uint32_t> waits(after.waits.begin() + static_cast<std::ptrdiff_t>(before.waits.size()), after.waits.end());
    const double minutes = static_cast<double>(o.ticks) / (60.0 * kTicksPerSecond) * sim.agentCount();
    const auto perMinute = [&](std::uint64_t a, std::uint64_t b) { return static_cast<double>(a - b) / minutes; };
    const auto share = [](std::uint64_t a, std::uint64_t b) { return b == 0 ? 0.0 : static_cast<double>(a) / static_cast<double>(b); };
    const TickStats plan = computeStats(planNs), tick = computeStats(tickNs);
    std::vector<AgentSnapshot> state;
    sim.snapshot(state);
    std::ostringstream row;
    row << o.impl << ',' << sim.agentCount() << ',' << o.scenario.seed << ',' << o.strollDraw << ',' << o.run.threads << ',' << o.label << ',' << o.ticks << ','
        << perMinute(after.requests, before.requests) << ',' << static_cast<double>(after.work - before.work) / o.ticks << ',' << after.queued << ',' << rank(waits, 50) << ','
        << rank(waits, 99) << ',' << perMinute(after.arrivals, before.arrivals) << ',' << perMinute(after.stuck, before.stuck) << ',' << perMinute(after.replans, before.replans) << ','
        << detours.size() << ',' << rank(detours, 50) << ',' << rank(detours, 90) << ',' << inWalls << ',' << share(members, looks) << ',' << share(close, members) << ','
        << share(followers, looks) << ',' << share(onHeels, followers) << ',' << static_cast<double>(sim.memoryBytes()) / 1e6 << ',' << plan.medianUs << ',' << plan.p99Us << ',' << tick.medianUs
        << ',' << tick.p99Us << ',' << tick.maxUs << ',' << std::hex << std::setw(16) << std::setfill('0') << fingerprint(state) << '\n';
    const std::string header = "impl,agents,seed,draw,threads,label,ticks,searches_per_min,work_per_tick,queued,wait_p50,wait_p99,arrivals_per_min,given_up_per_min,replans_per_min,"
                               "trips,detour_p50,detour_p90,in_walls,member_share,members_close,follower_share,on_heels,memory_mb,plan_median_us,plan_p99_us,tick_median_us,tick_p99_us,"
                               "tick_max_us,final_state\n";
    out << header << row.str();
    if (!o.summaryCsv.empty() && !writeRows(o.summaryCsv, header, row.str(), true)) return 2;
    if (!o.ticksCsv.empty()) { // the map, one row of squares per line
        std::ostringstream map;
        for (std::uint32_t y = 0; y < side; ++y)
            for (std::uint32_t x = 0; x < side; ++x) map << seen[std::size_t{y} * side + x] << (x + 1 < side ? ',' : '\n');
        if (!writeRows(o.ticksCsv, "", map.str(), false)) return 2;
    }
    return 0;
}

} // namespace throng
