#pragma once

#include "sim/common/job_system.h"
#include "sim/common/steering.h"
#include "sim/common/uniform_grid.h"
#include "sim/simulation.h"

#include <memory>
#include <vector>

// Step 3b: the structure of arrays of step 3, optimized on one thread with AVX2.
//
// Same grid, same cell order, same arithmetic, so the state stays bit-identical to the naive version. What
// changes is how the work is laid out for the CPU:
//   - Positions (and every other field) are split into x and y arrays, so 8 candidates load in one instruction.
//   - The neighbor search tests 8 candidates of a row at once, without a branch: the in-range lanes are packed
//     (permutation table) and appended to the agent's terms, which stay in registers.
//   - The terms are put in id order by a fixed sorting network on (id << 3 | lane) keys, so ids must stay below
//     2^29; an agent with more than 8 terms (dense crowds only) takes a scalar path.
//   - integrate runs on 8 agents at once, random draws included (64-bit multiplies built from 32-bit ones); the
//     rare goal change stays scalar (rejection sampling). It also
//     computes the grid cell of the new position, so the next counting sort and neighbor search read it.
// Square roots and divisions are correctly rounded in AVX2 as in scalar code, and no FMA is used, so each lane
// computes the same bits as steer::integrate. Rejection sampling (new goals) keeps its scalar loop.
//
// Step 4: the same code on several threads (RunOptions::threads > 1). A tick is three phases with a barrier
// between them: the counting sort (UniformGrid::buildFromCellsParallel), the copy into cell order (each band of
// the sort copies its own slots), and the update, in chunks of slots. Each agent is computed by one thread, which
// reads only `sorted_` and writes only its own slots of `cur_` (double buffering: no shared write), with the same
// code as on one thread; the result does not depend on the thread count. With one thread, no job system: the
// step-3b code path, unchanged.

namespace throng {

// One array per float field, plus the id. Index = slot, not id. Padded with kPad extra slots so that 8-wide
// loads near the end of a row never read past the allocation.
struct SimdArrays {
    static constexpr std::size_t kPad = 8;
    std::vector<float> px, py, vx, vy, gx, gy, wx, wy;
    std::vector<std::uint32_t> id;
    std::vector<std::uint32_t> cell; // grid cell of the position, cx | cy << 16, computed where the position is

    void resize(std::size_t n) {
        for (auto* v : {&px, &py, &vx, &vy, &gx, &gy, &wx, &wy}) v->assign(n + kPad, 0.0f);
        id.assign(n + kPad, 0);
        cell.assign(n + kPad, 0);
    }
};

class SimdSimulation final : public Simulation {
public:
    SimdSimulation(const ScenarioConfig& scenario, std::uint32_t threads);

    std::string_view name() const override { return "simd"; }
    void step() override;
    std::uint32_t tick() const override { return tick_; }
    std::uint32_t agentCount() const override { return count_; }
    float worldSide() const override { return side_; }
    void snapshot(std::vector<AgentSnapshot>& out) const override;
    std::uint64_t neighborTests() const override { return neighborTests_; }
    JobSystem* jobSystem() override { return jobs_.get(); }

private:
    // Per-thread memory: the scalar path's terms (grown when an agent has more terms than ever before) and the
    // neighbor test count. One cache line apart, so threads never write the same line.
    struct alignas(64) Scratch {
        std::vector<std::uint32_t> termId;
        std::vector<float> termX, termY;
        std::uint64_t tested = 0;
    };

    // Copies the state of slots [begin, end) of this tick's cell order from cur_ to sorted_.
    void gatherRange(std::size_t begin, std::size_t end);
    // Next state of sorted slots [begin, end), written to cur_; begin is a multiple of 8.
    void updateRange(std::size_t begin, std::size_t end, Scratch& scratch);

    // Separation terms of sorted slot i in ascending id order, written to termX/termY (8 floats each, 32-byte
    // aligned), +0.0f past the last term. Adds the candidates tested to `tested`. Returns false, writing nothing,
    // if the agent has more than 8 terms.
    bool sortedTerms(std::size_t i, std::uint64_t& tested, float* termX, float* termY);
    // Same sum, scalar, for an agent with more than 8 terms (dense crowds only).
    Vec2 separationScalar(std::size_t i, Scratch& scratch);
    // Next state of the 8 sorted slots [i, i + 8), written to cur_ at the same slots.
    void integrate8(std::size_t i, const float* sepX, const float* sepY);
    // Same for one slot, with steer::integrate (tail of the array).
    void integrate1(std::size_t i, Vec2 separation);
    // Grid cell of position p, packed as in SimdArrays::cell.
    std::uint32_t packCell(Vec2 p) const;

    std::uint32_t count_ = 0;
    std::uint64_t neighborTests_ = 0;
    SimdArrays cur_;    // state at the start of the tick, in the cell order of the previous tick
    SimdArrays sorted_; // the same state copied into this tick's cell order; read-only during the update
    UniformGrid grid_;
    std::unique_ptr<JobSystem> jobs_; // null with one thread
    std::vector<Scratch> scratch_;    // one per thread
    float side_ = 0.0f;
    std::uint64_t seed_ = 0;
    std::uint64_t seedHash_ = 0; // rng::splitmix64(seed_), the first step of every draw
    std::uint32_t tick_ = 0;
};

} // namespace throng
