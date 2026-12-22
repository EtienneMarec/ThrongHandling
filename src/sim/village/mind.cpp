#include "sim/village/mind.h"

#include <iterator>

namespace throng::village {

namespace {

constexpr float kHungry = 0.5f;    // time for a meal
constexpr float kStarving = 0.1f;  // leaves work for it
constexpr float kFull = 0.95f;     // enough
constexpr float kDirty = 0.4f;     // time to wash
constexpr float kWashWithin = 30.0f; // minutes to walk, at most
constexpr float kExhausted = 0.05f;
constexpr std::uint32_t kBedBefore = 600; // goes to bed 10 h before work
constexpr std::uint32_t kReadyBefore = 15; // minutes kept in hand on the way to work
constexpr std::uint32_t kEarly = 120;      // at most, at work before the shift

Choice goOn(const Situation& s) { return {s.action, s.object}; }

const Candidate* nearest(const Situation& s, Action action) {
    const Candidate* best = nullptr;
    for (const Candidate& c : s.candidates)
        if (c.action == action && (!best || c.minutes < best->minutes)) best = &c;
    return best;
}

// Goes on if it is already doing that; false if there is no place for it.
bool start(const Situation& s, Action action, Choice& out) {
    if (s.action == action && s.object != kNone) {
        out = goOn(s);
        return true;
    }
    const Candidate* c = nearest(s, action);
    if (!c) return false;
    out = {action, c->object};
    return true;
}

bool timeToWork(const Situation& s) {
    if (onShift(s.minute, s.workStart)) return true;
    const std::uint32_t since = minutesUntil(s.workStart, s.minute);
    const bool pause = since < kShift; // back in time for the second half
    const std::uint32_t left = pause ? kHalfShift + kBreak - since : minutesUntil(s.minute, s.workStart);
    // Once on the way, no turning back: the trip gets shorter as one walks, faster than the time left at first. And whoever
    // is early waits there.
    if (s.action == Action::Work && (pause ? !s.arrived : left <= kEarly)) return true;
    const Candidate* work = nearest(s, Action::Work);
    return static_cast<float>(left) <= (work ? work->minutes : 0.0f) + static_cast<float>(pause ? 0 : kReadyBefore);
}

// Not in the break: the washstands are at home, and it is short. Nor at the other end of the village, when the near ones are taken.
bool timeToWash(const Situation& s) {
    if (s.needs.clean >= kDirty || minutesUntil(s.workStart, s.minute) < kShift) return false;
    const Candidate* stand = nearest(s, Action::Wash);
    return stand && stand->minutes <= kWashWithin;
}

bool timeToSleep(const Situation& s) {
    const std::uint32_t left = minutesUntil(s.minute, s.workStart);
    return s.needs.sleep < kExhausted || (left <= kBedBefore && s.needs.sleep < kHungry);
}

} // namespace

Choice decideRandom(const Situation& s) {
    const std::uint32_t lasts = s.action == Action::Sleep || s.action == Action::Work ? 240 : 30;
    if (s.object != kNone && (!s.arrived || s.usedMinutes < lasts)) return goOn(s);
    if (s.candidates.empty()) return {};
    const Candidate& c = s.candidates[(s.random >> 32) * s.candidates.size() >> 32];
    return {c.action, c.object};
}

Choice decideStateMachine(const Situation& s) {
    Choice next;
    switch (s.action) {
    case Action::Sleep:
        if (timeToWork(s) && start(s, Action::Work, next)) return next;
        if (s.needs.sleep < 1.0f) return goOn(s);
        break;
    case Action::Eat:
        if (s.needs.hunger < kFull) return goOn(s);
        break;
    case Action::Work:
        if (s.needs.hunger < kStarving && start(s, Action::Eat, next)) return next;
        if (timeToWork(s)) return goOn(s);
        break;
    case Action::Wash:
        if (s.needs.clean < kFull) return goOn(s);
        break;
    case Action::Meet:
    case Action::Idle: break;
    }
    // The action is over, or can be interrupted.
    if (timeToWork(s) && start(s, Action::Work, next)) return next;
    if (s.needs.hunger < kHungry && start(s, Action::Eat, next)) return next;
    if (timeToWash(s) && start(s, Action::Wash, next)) return next;
    if (timeToSleep(s) && start(s, Action::Sleep, next)) return next;
    if (start(s, Action::Meet, next)) return next;
    return {};
}

// --- Behavior tree ---

namespace {

struct Node {
    enum class Kind : std::uint8_t { Selector, Sequence, Condition, Act };
    Kind kind;
    std::uint8_t skip;                      // nodes in this branch, itself included
    bool (*test)(const Situation&) = nullptr; // Condition
    Action action = Action::Idle;           // Act: takes the nearest place, or goes on; fails without any
};

constexpr Node selector(std::uint8_t size) { return {Node::Kind::Selector, size}; }
constexpr Node sequence(std::uint8_t size) { return {Node::Kind::Sequence, size}; }
constexpr Node when(bool (*test)(const Situation&)) { return {Node::Kind::Condition, 1, test}; }
constexpr Node act(Action action) { return {Node::Kind::Act, 1, nullptr, action}; }

bool starving(const Situation& s) { return s.needs.hunger < kStarving; }
bool hungry(const Situation& s) { return s.needs.hunger < kHungry; }
bool atTable(const Situation& s) { return s.action == Action::Eat && s.needs.hunger < kFull; }
bool washing(const Situation& s) { return s.action == Action::Wash && s.needs.clean < kFull; }
bool stillTired(const Situation& s) { return s.action == Action::Sleep && s.needs.sleep < 1.0f; }

// Depth first: a node, then its children.
constexpr Node kTree[] = {
    selector(26),
        sequence(3), when(starving), act(Action::Eat),
        sequence(3), when(atTable), act(Action::Eat), // above work: a meal cut short is taken again and again
        sequence(3), when(washing), act(Action::Wash),
        sequence(3), when(timeToWork), act(Action::Work),
        sequence(3), when(stillTired), act(Action::Sleep),
        sequence(3), when(hungry), act(Action::Eat),
        sequence(3), when(timeToWash), act(Action::Wash),
        sequence(3), when(timeToSleep), act(Action::Sleep),
        act(Action::Meet),
};
static_assert(kTree[0].skip == std::size(kTree));

bool runTree(const Node* node, const Situation& s, Choice& out) {
    switch (node->kind) {
    case Node::Kind::Condition: return node->test(s);
    case Node::Kind::Act: return start(s, node->action, out);
    case Node::Kind::Selector:
        for (const Node* child = node + 1; child < node + node->skip; child += child->skip)
            if (runTree(child, s, out)) return true;
        return false;
    case Node::Kind::Sequence:
        for (const Node* child = node + 1; child < node + node->skip; child += child->skip)
            if (!runTree(child, s, out)) return false;
        return true;
    }
    return false;
}

} // namespace

Choice decideBehaviorTree(const Situation& s) {
    Choice out;
    return runTree(kTree, s, out) ? out : Choice{};
}

// --- Utility ---

namespace {

constexpr float kWorkScore = 1.5f;     // on time, wherever it is
constexpr float kHungerScore = 2.2f;   // above work only when starving
constexpr float kNightScore = 0.35f;    // sleep, at night, for someone rested
constexpr float kDaySleepScore = 0.6f;
constexpr float kCompanyScore = 0.2f;   // better than nothing, even without the need
constexpr float kWashScore = 1.2f;
constexpr float kFarMinutes = 60.0f;    // a place this far is worth half
constexpr float kUnfinished = 0.8f;     // bonus of what is under way, until the need is served
constexpr float kInertia = 0.1f;        // and after

struct Wishes {
    float byAction[kActions];
    bool served[kActions];
};

Wishes wishes(const Situation& s) {
    const float hunger = 1.0f - s.needs.hunger, sleep = 1.0f - s.needs.sleep, social = 1.0f - s.needs.social, dirt = 1.0f - s.needs.clean;
    const bool night = minutesUntil(s.minute, s.workStart) <= kBedBefore;
    Wishes w{};
    const auto set = [&](Action a, float score, bool served) {
        w.byAction[static_cast<std::uint32_t>(a)] = score;
        w.served[static_cast<std::uint32_t>(a)] = served;
    };
    const bool work = timeToWork(s);
    set(Action::Work, work ? kWorkScore : 0.0f, !work);
    set(Action::Eat, kHungerScore * hunger * hunger * hunger, s.needs.hunger >= kFull);
    // By day, only the exhausted sleep.
    const float sleep4 = sleep * sleep * sleep * sleep;
    set(Action::Sleep, sleep > 0.0f ? (night ? kNightScore + sleep : kDaySleepScore * sleep4 * sleep4) : 0.0f, sleep <= 0.0f);
    set(Action::Wash, kWashScore * dirt * dirt, s.needs.clean >= kFull);
    set(Action::Meet, kCompanyScore + 0.3f * social * social, s.needs.social >= kFull);
    return w;
}

} // namespace

Choice decideUtility(const Situation& s) {
    const Wishes w = wishes(s);
    Choice best;
    float bestScore = 0.0f;
    if (s.object != kNone) {
        const auto a = static_cast<std::uint32_t>(s.action);
        best = goOn(s);
        // Work has no end to hurry to: it stops with the shift, and for a real hunger.
        bestScore = w.byAction[a] + (w.served[a] || s.action == Action::Work ? kInertia : kUnfinished);
        if (s.action == Action::Work && w.served[a]) bestScore = 0.0f;
    }
    for (const Candidate& c : s.candidates) {
        const float near = c.action == Action::Work ? 1.0f : kFarMinutes / (kFarMinutes + c.minutes);
        const float score = w.byAction[static_cast<std::uint32_t>(c.action)] * near;
        if (score > bestScore) {
            bestScore = score;
            best = {c.action, c.object};
        }
    }
    return best;
}

} // namespace throng::village
