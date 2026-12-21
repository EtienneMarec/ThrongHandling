#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <type_traits>
#include <vector>

// A small fork-join job system, written for the simulation's tick: a tick is a few phases, each one a loop over
// independent tasks, with a barrier between phases.
//
//   jobs.run(taskCount, [&](std::uint32_t task, std::uint32_t worker) { ... });
//
// runs every task once, spread over `threadCount()` threads (the caller is worker 0 and works too), and returns
// when all of them are done. Tasks are claimed one at a time from a shared counter, so a slow task does not hold
// back the others. Which thread runs which task changes from run to run: a task must only write its own outputs,
// so that the result never depends on it. `worker` (0 .. threadCount() - 1) indexes per-thread scratch memory.
//
// Between phases the workers spin for a short while, then sleep (std::atomic::wait). Standard C++ only, no OS
// header: the threads are placed by the OS within the affinity mask of the process.

namespace throng {

// Diagnosis of the barrier waits: what each thread did in each phase. Times are nowNs().
struct WorkerSpan {
    std::int64_t start = 0;       // the thread sees the phase
    std::int64_t end = 0;         // it finds no task left
    std::int64_t longestTask = 0; // duration of its longest task: a thread descheduled inside a task shows here
    std::uint32_t tasks = 0;
    std::uint32_t cpuStart = 0, cpuEnd = 0; // logical CPU at both ends
    bool slept = false;           // it had stopped spinning before this phase
};

struct PhaseTrace {
    std::int64_t begin = 0; // the caller publishes the phase
    std::int64_t end = 0;   // the caller passes the barrier
};

class JobSystem {
public:
    explicit JobSystem(std::uint32_t threadCount);
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    std::uint32_t threadCount() const { return static_cast<std::uint32_t>(workers_.size()) + 1; }

    template <typename F>
    void run(std::uint32_t taskCount, F&& f) {
        if (taskCount == 0) return;
        if (workers_.empty() || taskCount == 1) {
            for (std::uint32_t t = 0; t < taskCount; ++t) f(t, 0u);
            return;
        }
        runErased(taskCount, &f, [](void* fn, std::uint32_t task, std::uint32_t worker) {
            (*static_cast<std::remove_reference_t<F>*>(fn))(task, worker);
        });
    }

    // Records the next `phases` phases (then stops recording). Memory is allocated here, not while running.
    void startTrace(std::size_t phases);
    std::size_t tracedPhases() const { return tracedPhases_; }
    const PhaseTrace& phaseTrace(std::size_t phase) const { return phases_[phase]; }
    const WorkerSpan& workerSpan(std::size_t phase, std::uint32_t worker) const {
        return spans_[phase * threadCount() + worker];
    }

private:
    using Trampoline = void (*)(void*, std::uint32_t, std::uint32_t);

    void runErased(std::uint32_t taskCount, void* fn, Trampoline call);
    void workerLoop(std::uint32_t worker);
    void runTasks(std::uint32_t worker, bool slept);
    void runTasksTraced(std::uint32_t worker, bool slept);

    // The current phase. Written by the caller before it bumps generation_, read by the workers after they see the
    // new generation; the caller does not touch them again before every worker has finished the phase.
    void* fn_ = nullptr;
    Trampoline call_ = nullptr;
    std::uint32_t taskCount_ = 0;
    bool tracing_ = false; // this phase is recorded, at index tracedPhases_

    alignas(64) std::atomic<std::uint32_t> nextTask_{0};
    alignas(64) std::atomic<std::uint32_t> finishedWorkers_{0};
    alignas(64) std::atomic<std::uint64_t> generation_{0};
    std::atomic<bool> stop_{false};
    std::vector<PhaseTrace> phases_;
    std::vector<WorkerSpan> spans_; // [phase * threadCount() + worker]
    std::size_t tracedPhases_ = 0;
    std::vector<std::thread> workers_;
};

} // namespace throng
