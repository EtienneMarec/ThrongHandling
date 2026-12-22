#include "sim/common/job_system.h"

#include "core/clock.h"

#include <algorithm>
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#elif !defined(__EMSCRIPTEN__)
#include <x86intrin.h>
#endif

namespace throng {

namespace {

// How long a worker spins on a new phase before it sleeps: about 50 us at ~40 cycles per pause. Phases of one
// tick follow each other within microseconds, so the workers stay awake through a tick.
constexpr int kSpinPauses = 4000;

constexpr std::uint32_t kGateOpen = 1u << 31;

// One step of a busy wait. Every 64th gives the CPU to a thread ready to run on it, if there is one: the OS
// sometimes puts two of our threads on the same CPU, and a spinning one would hold back the one with work.
void spinOnce(int spin) {
    if (spin % 64 == 63) std::this_thread::yield();
    else _mm_pause();
}

// Logical CPU running this thread, without an OS call: Windows and Linux both keep its number in TSC_AUX.
std::uint32_t currentCpu() {
#ifdef __EMSCRIPTEN__
    return 0; // WebAssembly does not tell
#else
    unsigned aux = 0;
    __rdtscp(&aux);
    return aux & 0xFFFu;
#endif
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
    s.entered = true;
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
    ++phaseId_;
    gate_.store(kGateOpen, std::memory_order_release); // publishes the phase above
    generation_.store(phaseId_, std::memory_order_release); // after the gate: a worker woken by it finds it open
    generation_.notify_all();

    runTasks(0, false);

    // Every task is claimed. Close the phase and wait for the workers inside it only: one that the OS has not run
    // yet has nothing left to do, and will find the gate closed.
    gate_.fetch_and(~kGateOpen, std::memory_order_relaxed);
    for (int spin = 0; gate_.load(std::memory_order_acquire) != 0; ++spin) spinOnce(spin);
    if (tracing_) phases_[tracedPhases_++].end = nowNs();
}

bool JobSystem::enterPhase() {
    std::uint32_t gate = gate_.load(std::memory_order_relaxed);
    while (gate & kGateOpen) {
        if (gate_.compare_exchange_weak(gate, gate + 1, std::memory_order_acquire, std::memory_order_relaxed)) {
            return true;
        }
    }
    return false;
}

void JobSystem::workerLoop(std::uint32_t worker) {
    std::uint64_t seen = 0;
    for (;;) {
        std::uint64_t g = generation_.load(std::memory_order_acquire);
        for (int spin = 0; g <= seen && spin < kSpinPauses; ++spin) {
            spinOnce(spin);
            g = generation_.load(std::memory_order_acquire);
        }
        const bool slept = g <= seen;
        while (g <= seen) {
            generation_.wait(g, std::memory_order_acquire);
            g = generation_.load(std::memory_order_acquire);
        }
        seen = g;
        if (stop_.load(std::memory_order_relaxed)) return;
        if (!enterPhase()) continue;
        seen = phaseId_; // may be newer than g, if the phase of g ended in between
        runTasks(worker, slept);
        gate_.fetch_sub(1, std::memory_order_release);
    }
}

} // namespace throng
