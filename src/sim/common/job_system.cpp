#include "sim/common/job_system.h"

#include "core/clock.h"

#include <algorithm>
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

namespace throng {

namespace {

// How long a worker spins on a new phase before it sleeps: about 50 us at ~40 cycles per pause. Phases of one
// tick follow each other within microseconds, so the workers stay awake through a tick.
constexpr int kSpinPauses = 4000;

// Logical CPU running this thread, without an OS call: Windows and Linux both keep its number in TSC_AUX.
std::uint32_t currentCpu() {
    unsigned aux = 0;
    __rdtscp(&aux);
    return aux & 0xFFFu;
}

} // namespace

JobSystem::JobSystem(std::uint32_t threadCount) {
    const std::uint32_t extra = threadCount > 1 ? threadCount - 1 : 0;
    workers_.reserve(extra);
    for (std::uint32_t w = 1; w <= extra; ++w) workers_.emplace_back([this, w] { workerLoop(w); });
}

JobSystem::~JobSystem() {
    stop_.store(true, std::memory_order_relaxed);
    generation_.fetch_add(1, std::memory_order_release);
    generation_.notify_all();
    for (std::thread& t : workers_) t.join();
}

void JobSystem::startTrace(std::size_t phases) {
    phases_.assign(phases, {});
    spans_.assign(phases * threadCount(), {});
    tracedPhases_ = 0;
}

void JobSystem::runTasksTraced(std::uint32_t worker, bool slept) {
    WorkerSpan& span = spans_[tracedPhases_ * threadCount() + worker];
    WorkerSpan s;
    s.slept = slept;
    s.cpuStart = currentCpu();
    s.start = nowNs();
    std::int64_t last = s.start;
    for (;;) {
        const std::uint32_t task = nextTask_.fetch_add(1, std::memory_order_relaxed);
        if (task >= taskCount_) break;
        call_(fn_, task, worker);
        const std::int64_t now = nowNs();
        s.longestTask = std::max(s.longestTask, now - last);
        last = now;
        ++s.tasks;
    }
    s.end = nowNs();
    s.cpuEnd = currentCpu();
    span = s;
}

void JobSystem::runTasks(std::uint32_t worker, bool slept) {
    if (tracing_) return runTasksTraced(worker, slept);
    for (;;) {
        const std::uint32_t task = nextTask_.fetch_add(1, std::memory_order_relaxed);
        if (task >= taskCount_) return;
        call_(fn_, task, worker);
    }
}

void JobSystem::runErased(std::uint32_t taskCount, void* fn, Trampoline call) {
    fn_ = fn;
    call_ = call;
    taskCount_ = taskCount;
    tracing_ = tracedPhases_ < phases_.size();
    if (tracing_) phases_[tracedPhases_].begin = nowNs();
    nextTask_.store(0, std::memory_order_relaxed);
    finishedWorkers_.store(0, std::memory_order_relaxed);
    generation_.fetch_add(1, std::memory_order_release); // publishes the phase above
    generation_.notify_all();

    runTasks(0, false);

    // Wait until every worker has left the phase, not only until the tasks are done: a worker still reading
    // nextTask_ must not see the next phase's counter.
    const auto others = static_cast<std::uint32_t>(workers_.size());
    while (finishedWorkers_.load(std::memory_order_acquire) != others) _mm_pause();
    if (tracing_) phases_[tracedPhases_++].end = nowNs();
}

void JobSystem::workerLoop(std::uint32_t worker) {
    std::uint64_t seen = 0;
    for (;;) {
        std::uint64_t g = generation_.load(std::memory_order_acquire);
        for (int spin = 0; g == seen && spin < kSpinPauses; ++spin) {
            _mm_pause();
            g = generation_.load(std::memory_order_acquire);
        }
        const bool slept = g == seen;
        while (g == seen) {
            generation_.wait(seen, std::memory_order_acquire);
            g = generation_.load(std::memory_order_acquire);
        }
        seen = g;
        if (stop_.load(std::memory_order_relaxed)) return;
        runTasks(worker, slept);
        finishedWorkers_.fetch_add(1, std::memory_order_release);
    }
}

} // namespace throng
