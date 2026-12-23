#pragma once

#include "sim/common/uniform_grid.h"
#include "sim/village/village_sim.h"

#include <cstdint>
#include <span>
#include <vector>

// Track B2: who sees or hears what, in a village that somebody watches. A few people are thieves: whoever has one in front of them,
// near enough and without a wall in between, should notice. Shouts are heard around, twice less far through a wall. This layer reads
// the village and changes nothing in it.
//
// Finding who could see is cheap: thieves are few, so the search starts from them. Making sure that no wall is in between costs a ray
// for each pair, and most rays end in a wall, at every tick again. So there is a budget of rays per tick; what is left waits.
//
// A tick (step(), after the one of the village):
//   1. each thief looks for the people who may see them: distance, then angle;                      [thieves, on every thread]
//   2. the pairs that wait for a ray are put in order and the first ones get it;                    [one thread, a partial sort]
//   3. the rays;                                                                                    [rays, on every thread]
//   4. who has noticed remembers it for a while, and needs no ray for that thief until then.
// The result does not depend on the threads: each of them writes its own pairs, and the order has no ties.

namespace throng::village {

inline constexpr float kSeeRadius = 20.0f, kHearRadius = 25.0f, kHearThroughWall = 12.5f; // m
inline constexpr std::uint32_t kRememberTicks = 600; // 10 s
inline constexpr float kNearPlayer = 40.0f;          // m

enum class SenseOrder : std::uint8_t {
    Everything, // no budget: a ray for each pair at each tick
    ById,       // a budget, spent in the order of the numbers: the simplest thing to do
    Nearest,    // a budget, first for those around the player, then for those who have waited longest
    Deadline    // a budget, for the most urgent: a pair should not wait more than kNearWait around the player, kFarWait elsewhere
};
inline constexpr std::uint32_t kNearWait = 10, kFarWait = 30; // ticks
struct SenseOptions {
    std::uint32_t thieves = 100;
    std::uint32_t raysPerTick = 1000;
    SenseOrder order = SenseOrder::Deadline;
    bool wallsStay = true; // after a wall, no other ray for the pair until one of the two has moved
};

struct Shout {
    std::uint32_t tick = 0;
    Vec2 position;
};
// A shout every two seconds, where somebody is, drawn from the seed.
bool shoutAt(const VillageSimulation& village, std::uint64_t seed, std::uint32_t tick, Shout& out);
// `count` different people, in ascending id.
std::vector<std::uint32_t> pickThieves(std::uint64_t seed, std::uint32_t people, std::uint32_t count);

// Where everybody looks: the way they walk, or walked last.
class Headings {
public:
    explicit Headings(const VillageSimulation& village) : village_(village), heading_(village.agentCount(), Vec2{1.0f, 0.0f}) {}
    void update(std::uint32_t id) {
        const Vec2 v = village_.walkers().velocity(id);
        if (lengthSquared(v) > 0.01f) heading_[id] = v;
    }
    Vec2 operator[](std::uint32_t id) const { return heading_[id]; }

private:
    const VillageSimulation& village_;
    std::vector<Vec2> heading_;
};
// Within kSeeRadius and 60 degrees on each side of `heading`; walls not counted.
constexpr bool inView(Vec2 heading, Vec2 toTarget) {
    const float along = dot(heading, toTarget), far = lengthSquared(toTarget);
    // & and not &&: no branch.
    return (static_cast<int>(far <= kSeeRadius * kSeeRadius) & static_cast<int>(along >= 0.0f) & static_cast<int>(along * along >= 0.25f * far * lengthSquared(heading))) != 0;
}

class Perception {
public:
    struct Notice {
        std::uint32_t thief, viewer; // thief: an index in thieves()
    };
    struct Heard {
        std::uint32_t shoutTick, listener;
    };

    Perception(const VillageSimulation& village, JobSystem& jobs, std::uint64_t seed, const SenseOptions& options);

    void step(Vec2 player);

    const std::vector<std::uint32_t>& thieves() const { return thieves_; }
    // In the last step.
    const std::vector<Notice>& noticed() const { return noticed_; }
    const std::vector<Heard>& heard() const { return heard_; }
    std::uint32_t rays() const { return rays_; }
    std::uint32_t waiting() const { return waiting_; } // pairs left without a ray
    std::uint64_t stateHash() const;

private:
    // Somebody who has this thief in view, or remembers them.
    struct Pair {
        std::uint32_t viewer;
        std::uint32_t since; // tick of the last ray, or of the first moment in view
        std::uint32_t knownUntil;
        std::uint32_t wall; // 1: there was a wall at the last ray
    };
    struct Thief {
        std::vector<Pair> pairs, next;
        std::vector<std::uint64_t> asks;
    };
    struct Spot {
        Vec2 position, heading;
        std::uint32_t id;
        bool awake;
    };
    struct Listener {
        std::uint32_t shoutTick, id;
        Vec2 position, shout; // when it was heard
    };

    void look(std::uint32_t t, std::uint32_t worker, Vec2 player);
    void listen();
    // Writes to `out` the indices in spots_ of those awake for whom keep(spot), among the cells within `radius` of `at`; returns how many.
    template <typename Keep>
    std::size_t around(Vec2 at, float radius, std::vector<std::uint32_t>& out, Keep&& keep) const;

    const VillageSimulation& village_;
    JobSystem& jobs_;
    std::uint64_t seed_;
    SenseOptions options_;
    std::vector<std::uint32_t> thieves_;
    Headings headings_;
    std::vector<Vec2> positions_;
    std::vector<std::uint32_t> movedAt_; // by inhabitant: the last tick with another position than the one before
    std::vector<std::uint32_t> cells_; // by inhabitant, for grid_
    UniformGrid grid_;
    std::vector<Spot> spots_; // in the order of grid_, so that those of a place are read together
    std::vector<Thief> of_; // by thief
    std::vector<std::vector<std::uint32_t>> found_;   // by worker: scratch of around()
    std::vector<std::vector<std::uint32_t>> placeOf_; // by worker, then by inhabitant: scratch, where they are in Thief::pairs
    std::vector<Listener> listeners_;
    std::vector<std::uint64_t> asks_;
    std::vector<std::uint8_t> clear_;
    std::vector<Notice> noticed_;
    std::vector<Heard> heard_;
    std::uint32_t rays_ = 0, waiting_ = 0;
};

} // namespace throng::village
