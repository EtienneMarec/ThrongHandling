#pragma once

#include "sim/village/village.h"

#include <cstdint>
#include <span>

// How an inhabitant chooses what to do. Every architecture gets the same Situation and gives back a Choice; needs, objects,
// the search for candidates, trips and reservations are the same for all (sim/village/village_sim.h). A mind is a pure
// function: no memory but the action under way, no access to the rest of the village.

namespace throng::village {

enum class Action : std::uint8_t { Idle, Sleep, Work, Eat, Meet, Wash };
inline constexpr std::uint32_t kActions = 6;

inline constexpr std::uint32_t kMinutesPerDay = 1440;
inline constexpr std::uint32_t kHalfShift = 240, kBreak = 60; // two halves of 4 h, with an hour in between
inline constexpr std::uint32_t kShift = 2 * kHalfShift + kBreak;

struct Needs {
    float hunger = 1.0f, sleep = 1.0f, social = 1.0f, clean = 1.0f; // from 0 (urgent) to 1 (satisfied)
};

// A place that has room.
struct Candidate {
    std::uint32_t object = kNone;
    Action action = Action::Idle;
    float minutes = 0.0f;       // to walk there, about
    float gainPerMinute = 0.0f; // of the need it serves
};
inline constexpr std::uint32_t kMaxCandidates = 16;

struct Situation {
    Needs needs;
    std::uint32_t minute = 0;       // of the day
    std::uint32_t workStart = 0;    // minute of the day
    // What it is doing: on the way to `object`, or using it for `usedMinutes`.
    Action action = Action::Idle;
    std::uint32_t object = kNone;
    bool arrived = false;
    std::uint32_t usedMinutes = 0;
    // The places it can choose among: its bed and its workplace first, then the nearest objects for the other needs.
    std::span<const Candidate> candidates;
    std::uint64_t random = 0; // drawn for this decision
};

struct Choice {
    Action action = Action::Idle;
    std::uint32_t object = kNone; // the one it has already: go on
};

enum class MindKind : std::uint8_t { Random, StateMachine, BehaviorTree, Utility };

// Minutes from `minute` to `target`, both of the day, going forward.
constexpr std::uint32_t minutesUntil(std::uint32_t minute, std::uint32_t target) {
    return (target + kMinutesPerDay - minute) % kMinutesPerDay;
}
// True during the two halves of the shift, break excluded.
constexpr bool onShift(std::uint32_t minute, std::uint32_t workStart) {
    const std::uint32_t since = minutesUntil(workStart, minute);
    return since < kHalfShift || (since >= kHalfShift + kBreak && since < kShift);
}

// The control: anything possible, at random, each time an action ends.
Choice decideRandom(const Situation& s);
// A state per action; each one knows when it ends and what comes next.
Choice decideStateMachine(const Situation& s);

// Conditions and actions in a tree read from the top at every decision: the first branch that can run wins (Isla,
// "Handling Complexity in the Halo 2 AI", GDC 2005).
Choice decideBehaviorTree(const Situation& s);
// A score for every place, from the needs, the hour and the distance: the best one wins (Mark and Dill, "Improving AI Decision
// Modeling Through Utility Theory", GDC 2010). What is under way gets a bonus, so that nobody wavers.
Choice decideUtility(const Situation& s);

inline Choice decide(MindKind kind, const Situation& s) {
    switch (kind) {
    case MindKind::Random: return decideRandom(s);
    case MindKind::StateMachine: return decideStateMachine(s);
    case MindKind::BehaviorTree: return decideBehaviorTree(s);
    case MindKind::Utility: return decideUtility(s);
    }
    return {};
}

} // namespace throng::village
