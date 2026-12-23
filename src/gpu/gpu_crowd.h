#pragma once

#include "core/scenario.h"
#include "core/vec2.h"
#include "sim/simulation.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Track C4: the open ground of steps 1 to 4 on the graphics card (Direct3D 11, crowd.hlsl), the same bits as the versions of the processor.
// A library of its own: throng_sim has no code that depends on the system.

namespace throng::gpu {

// What the processor gets, or gives, at every tick.
enum class Traffic : std::uint8_t {
    None, // the crowd stays on the card
    Read, // positions and velocities come back, and the tick waits for them
    Late, // the ones of the tick before come back: nothing to wait for, if the card has finished
    Both, // the whole state belongs to the processor: sent, computed, read again
};

struct Options {
    Traffic traffic = Traffic::Read;
    bool sameBits = true; // corrected divisions and square roots
    int adapter = -1;     // index in adapters(), or -1: the one with the most memory of its own
};

struct Adapter {
    std::string name;
    std::uint64_t ownMemory = 0; // bytes
};
std::vector<Adapter> adapters();

class Crowd {
public:
    // Throws std::runtime_error, with the reason, if there is no such card or a shader does not compile.
    Crowd(const ScenarioConfig& scenario, const Options& options);
    ~Crowd();

    // One tick. With Traffic::None it only sends the commands: finish() waits for them.
    void step();
    // Waits until the card has done everything.
    void finish();
    // Time of the last ticks on the card (ns), oldest first, each given once. Empty while they are not known.
    std::vector<std::int64_t> takeCardTimes();

    const std::string& cardName() const;
    std::uint32_t tick() const;
    std::uint64_t bytesPerTick() const;
    // Waits for the card and reads everything: not for the timed part.
    void snapshot(std::vector<AgentSnapshot>& out);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace throng::gpu
