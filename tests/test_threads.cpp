#include "bench/bench.h"
#include "core/rng.h"
#include "sim/common/job_system.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <sstream>
#include <thread>
#include <vector>

using namespace throng;

namespace {

int compareThreads(std::uint32_t threads, std::uint32_t agents, float density, std::uint32_t ticks,
                   std::string& report) {
    Options o;
    o.headless = true;
    o.impl = "simd";
    o.run.threads = threads;
    o.compareWith = "simd";
    o.runB.threads = 1;
    o.scenario.agentCount = agents;
    o.scenario.density = density;
    o.warmup = 0;
    o.ticks = ticks;
    std::ostringstream out, err;
    const int code = runCompare(o, out, err);
    report = out.str() + err.str();
    return code;
}

} // namespace

TEST_CASE("job system: every task runs exactly once, phase after phase") {
    for (std::uint32_t threads : {1u, 2u, 3u, 8u}) {
        JobSystem jobs(threads);
        CHECK(jobs.threadCount() == threads);
        std::vector<std::atomic<std::uint32_t>> runs(997);
        bool workerInRange = true;
        for (int phase = 0; phase < 300; ++phase) {
            const std::uint32_t tasks = 1 + static_cast<std::uint32_t>(phase * 7 % 997);
            jobs.run(tasks, [&](std::uint32_t task, std::uint32_t worker) {
                runs[task].fetch_add(1, std::memory_order_relaxed);
                if (worker >= threads) workerInRange = false;
            });
            std::uint32_t wrong = 0;
            for (std::uint32_t t = 0; t < runs.size(); ++t) {
                if (runs[t].load() != (t < tasks ? 1u : 0u)) ++wrong;
                runs[t].store(0);
            }
            REQUIRE(wrong == 0);
        }
        CHECK(workerInRange);
    }
}

TEST_CASE("job system: phases stay separate when threads arrive late (more threads than CPUs)") {
    // Tiny phases on far too many threads: most workers find the phase closed. Each phase must still run its own
    // function on its own tasks, all done when run() returns.
    const std::uint32_t threads = 2 * std::max(4u, std::thread::hardware_concurrency());
    JobSystem jobs(threads);
    constexpr std::size_t kTraced = 100;
    jobs.startTrace(kTraced);
    std::uint32_t wrong = 0;
    for (std::uint32_t phase = 0; phase < 5000; ++phase) {
        const std::uint32_t tasks = 2 + phase % 5;
        std::uint32_t written[6] = {}; // plain memory: the barrier alone makes it safe to read
        jobs.run(tasks, [&written, phase](std::uint32_t task, std::uint32_t) { written[task] += phase + 1; });
        for (std::uint32_t t = 0; t < 6; ++t) wrong += written[t] != (t < tasks ? phase + 1 : 0u);
    }
    CHECK(wrong == 0);

    REQUIRE(jobs.tracedPhases() == kTraced);
    for (std::size_t p = 0; p < kTraced; ++p) {
        std::uint32_t tasks = 0;
        for (std::uint32_t w = 0; w < threads; ++w) tasks += jobs.workerSpan(p, w).tasks;
        CHECK(tasks == 2 + p % 5);
    }
}

TEST_CASE("grid: the parallel counting sort gives the same cells as the serial one, for any thread count") {
    for (std::uint32_t n : {1u, 7u, 3000u, 50000u}) {
        UniformGrid serial, parallel;
        serial.configure(400.0f, 2.0f);
        parallel.configure(400.0f, 2.0f);
        const std::uint32_t dim = serial.dim();
        std::vector<std::uint32_t> cells(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            // Clustered in a few rows half of the time, so some bands are empty and others crowded.
            const std::uint64_t r = rng::bits(7, i, n, 0);
            const std::uint32_t cx = static_cast<std::uint32_t>(r % dim);
            const std::uint32_t cy = (r >> 32) % 2 ? static_cast<std::uint32_t>((r >> 40) % 3) : (r >> 20) % dim;
            cells[i] = cx | cy << 16;
        }
        serial.buildFromCells(cells);
        for (std::uint32_t threads : {2u, 3u, 7u, 20u}) {
            JobSystem jobs(threads);
            std::vector<std::atomic<std::uint32_t>> covered(n);
            parallel.buildFromCellsParallel(cells, jobs, [&](std::size_t begin, std::size_t end) {
                for (std::size_t k = begin; k < end; ++k) covered[k].fetch_add(1);
            });
            std::uint32_t wrongCells = 0, wrongCover = 0;
            for (std::uint32_t cy = 0; cy < dim; ++cy) {
                for (std::uint32_t cx = 0; cx < dim; ++cx) {
                    const auto a = serial.cell(cx, cy), b = parallel.cell(cx, cy);
                    if (a.data() - serial.items().data() != b.data() - parallel.items().data() ||
                        !std::equal(a.begin(), a.end(), b.begin(), b.end()))
                        ++wrongCells;
                }
            }
            for (std::uint32_t k = 0; k < n; ++k) wrongCover += covered[k].load() != 1;
            INFO("agents=" << n << " threads=" << threads);
            CHECK(wrongCells == 0);
            CHECK(wrongCover == 0);
        }
    }
}

TEST_CASE("simd: same state at every tick on 2 to 20 threads as on one") {
    for (std::uint32_t threads : {2u, 3u, 6u, 13u, 20u}) {
        std::string report;
        INFO("threads=" << threads);
        CHECK(compareThreads(threads, 20003, 0.25f, 120, report) == 0);
        INFO(report);
        CHECK(report.find("IDENTICAL") == 0);
    }
}

TEST_CASE("simd threads: fewer agents than one task, and a dense crowd (scalar path on every thread)") {
    std::string report;
    CHECK(compareThreads(4, 1001, 0.25f, 200, report) == 0);
    CHECK(report.find("IDENTICAL") == 0);
    CHECK(compareThreads(6, 3000, 3.0f, 100, report) == 0);
    INFO(report);
    CHECK(report.find("IDENTICAL") == 0);
}

TEST_CASE("simd threads: the neighbor test count does not depend on the thread count") {
    ScenarioConfig sc;
    sc.seed = 3;
    sc.agentCount = 9000;
    auto one = makeSimulation("simd", sc, RunOptions{1});
    auto six = makeSimulation("simd", sc, RunOptions{6});
    REQUIRE(one);
    REQUIRE(six);
    for (int t = 0; t < 30; ++t) {
        one->step();
        six->step();
    }
    CHECK(one->neighborTests() == six->neighborTests());
}
