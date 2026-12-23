#include "sim/village/perception.h"

#include "core/fingerprint.h"
#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/nav/follow_path.h"
#include "sim/village/talk_events.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kThief = 70, kShout = 71;
constexpr std::uint32_t kShoutEvery = 120; // ticks
constexpr float kCell = 5.0f; // m: small against the radii, to leave the corners out
constexpr std::uint32_t kPeoplePerTask = 1024, kRaysPerTask = 64;

// A pair in one number: the thief, then its rank among the pairs of that thief. What comes first is above.
constexpr std::uint32_t kRankBits = 16, kThiefBits = 12;
constexpr std::uint32_t kPlaceBits = kRankBits + kThiefBits;

constexpr std::uint32_t tasksFor(std::size_t n, std::uint32_t each) { return static_cast<std::uint32_t>((n + each - 1) / each); }

} // namespace

bool shoutAt(const VillageSimulation& village, std::uint64_t seed, std::uint32_t tick, Shout& out) {
    if (tick % kShoutEvery != 0) return false;
    const auto who = static_cast<std::uint32_t>(rng::bits(seed, 0, tick, steer::kVillageBase + kShout) % village.agentCount());
    out = {tick, village.walkers().position(who)};
    return awake(village, who);
}

std::vector<std::uint32_t> pickThieves(std::uint64_t seed, std::uint32_t people, std::uint32_t count) {
    std::vector<std::uint32_t> ids(people);
    std::iota(ids.begin(), ids.end(), 0u);
    count = std::min(count, people);
    for (std::uint32_t k = 0; k < count; ++k) std::swap(ids[k], ids[k + rng::bits(seed, k, 0, steer::kVillageBase + kThief) % (people - k)]);
    ids.resize(count);
    std::sort(ids.begin(), ids.end());
    return ids;
}

Perception::Perception(const VillageSimulation& village, JobSystem& jobs, std::uint64_t seed, const SenseOptions& options)
    : village_(village), jobs_(jobs), seed_(seed), options_(options), thieves_(pickThieves(seed, village.agentCount(), options.thieves)),
      headings_(village), positions_(village.agentCount()), movedAt_(village.agentCount(), 0), cells_(village.agentCount()), spots_(village.agentCount()), of_(thieves_.size()) {
    if (options.thieves >= 1u << kThiefBits) throw std::invalid_argument("too many thieves");
    found_.resize(jobs.threadCount());
    placeOf_.assign(jobs.threadCount(), std::vector<std::uint32_t>(village.agentCount(), kNone));
    grid_.configure(village.worldSide(), kCell);
}

void Perception::step(Vec2 player) {
    noticed_.clear();
    heard_.clear();
    const auto people = static_cast<std::uint32_t>(cells_.size());
    jobs_.run(tasksFor(people, kPeoplePerTask), [&](std::uint32_t task, std::uint32_t) {
        for (std::uint32_t id = task * kPeoplePerTask, end = std::min(people, id + kPeoplePerTask); id < end; ++id) {
            headings_.update(id);
            const Vec2 p = village_.walkers().position(id);
            if (p.x != positions_[id].x || p.y != positions_[id].y) movedAt_[id] = village_.tick();
            positions_[id] = p;
            cells_[id] = grid_.cellCoord(p.x) | grid_.cellCoord(p.y) << 16;
        }
    });
    grid_.buildFromCellsParallel(cells_, jobs_, [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            const std::uint32_t id = grid_.items()[i];
            spots_[i] = {positions_[id], headings_[id], id, awake(village_, id)};
        }
    });
    listen();
    jobs_.run(static_cast<std::uint32_t>(of_.size()), [&](std::uint32_t t, std::uint32_t worker) { look(t, worker, player); });

    asks_.clear();
    for (const Thief& thief : of_) asks_.insert(asks_.end(), thief.asks.begin(), thief.asks.end());
    const bool everything = options_.order == SenseOrder::Everything;
    // Shouts first: they are rare, and there is no second chance to hear them.
    const std::size_t shouts = everything ? listeners_.size() : std::min<std::size_t>(listeners_.size(), options_.raysPerTick);
    const std::size_t sights = everything ? asks_.size() : std::min(asks_.size(), options_.raysPerTick - shouts);
    if (sights < asks_.size()) std::nth_element(asks_.begin(), asks_.begin() + static_cast<std::ptrdiff_t>(sights), asks_.end());
    rays_ = static_cast<std::uint32_t>(shouts + sights);
    waiting_ = static_cast<std::uint32_t>(listeners_.size() + asks_.size()) - rays_;

    clear_.assign(rays_, 0);
    const NavGrid& map = village_.village().grid;
    jobs_.run(tasksFor(rays_, kRaysPerTask), [&](std::uint32_t task, std::uint32_t) {
        for (std::size_t i = std::size_t{task} * kRaysPerTask, end = std::min<std::size_t>(rays_, i + kRaysPerTask); i < end; ++i) {
            if (i < shouts) {
                clear_[i] = nav::clearLine(map, listeners_[i].position, listeners_[i].shout);
                continue;
            }
            const std::uint64_t place = asks_[i - shouts] & ((1u << kPlaceBits) - 1);
            const auto t = static_cast<std::uint32_t>(place >> kRankBits);
            Pair& pair = of_[t].pairs[place & ((1u << kRankBits) - 1)];
            clear_[i] = nav::clearLine(map, positions_[pair.viewer], positions_[thieves_[t]]);
            pair.since = village_.tick();
            pair.wall = !clear_[i];
            if (clear_[i]) pair.knownUntil = village_.tick() + kRememberTicks;
        }
    });

    for (std::size_t i = 0; i < shouts; ++i)
        if (clear_[i]) heard_.push_back({listeners_[i].shoutTick, listeners_[i].id});
    listeners_.erase(listeners_.begin(), listeners_.begin() + static_cast<std::ptrdiff_t>(shouts));
    for (std::size_t i = shouts; i < rays_; ++i) {
        if (!clear_[i]) continue;
        const std::uint64_t place = asks_[i - shouts] & ((1u << kPlaceBits) - 1);
        const auto t = static_cast<std::uint32_t>(place >> kRankBits);
        noticed_.push_back({t, of_[t].pairs[place & ((1u << kRankBits) - 1)].viewer});
    }
    // nth_element leaves the first ones in an order of its own.
    std::sort(noticed_.begin(), noticed_.end(), [](const Notice& a, const Notice& b) { return a.thief != b.thief ? a.thief < b.thief : a.viewer < b.viewer; });
}

template <typename Keep>
std::size_t Perception::around(Vec2 at, float radius, std::vector<std::uint32_t>& out, Keep&& keep) const {
    // A little more than the radius, for the rounding of the cells.
    const float reach = radius * UniformGrid::kCellMargin;
    const std::uint32_t x0 = grid_.cellCoord(at.x - reach), x1 = grid_.cellCoord(at.x + reach);
    const std::uint32_t* const items = grid_.items().data();
    std::size_t count = 0;
    for (std::uint32_t y = grid_.cellCoord(at.y - reach), last = grid_.cellCoord(at.y + reach); y <= last; ++y) {
        const std::span<const std::uint32_t> to = grid_.cell(x1, y);
        const auto begin = static_cast<std::uint32_t>(grid_.cell(x0, y).data() - items), end = static_cast<std::uint32_t>(to.data() + to.size() - items);
        if (out.size() < count + (end - begin)) out.resize(2 * (count + (end - begin)));
        // Without a branch: one in four is kept, which no processor can guess.
        for (std::uint32_t i = begin; i < end; ++i) {
            out[count] = i;
            count += static_cast<std::size_t>(static_cast<int>(spots_[i].awake) & static_cast<int>(keep(spots_[i])));
        }
    }
    return count;
}

void Perception::listen() {
    Shout shout;
    if (!shoutAt(village_, seed_, village_.tick(), shout)) return;
    std::vector<std::uint32_t>& found = found_[0];
    const std::size_t count = around(shout.position, kHearRadius, found, [&](const Spot& s) { return lengthSquared(s.position - shout.position) <= kHearRadius * kHearRadius; });
    for (std::size_t i = 0; i < count; ++i) {
        const Spot& s = spots_[found[i]];
        const float far = lengthSquared(s.position - shout.position);
        if (far <= kHearThroughWall * kHearThroughWall) heard_.push_back({shout.tick, s.id});
        else listeners_.push_back({shout.tick, s.id, s.position, shout.position});
    }
}

void Perception::look(std::uint32_t t, std::uint32_t worker, Vec2 player) {
    Thief& thief = of_[t];
    const std::uint32_t self = thieves_[t], tick = village_.tick();
    const Vec2 at = positions_[self];
    std::vector<std::uint32_t>& place = placeOf_[worker];
    for (std::uint32_t i = 0; i < thief.pairs.size(); ++i) place[thief.pairs[i].viewer] = i;

    // Those in view, in the order of the grid, with what is known of them...
    thief.next.clear();
    thief.asks.clear();
    std::vector<std::uint32_t>& found = found_[worker];
    const std::size_t count = around(at, kSeeRadius, found, [&](const Spot& s) { return inView(s.heading, at - s.position); });
    for (std::size_t i = 0; i < count; ++i) {
        const Spot& s = spots_[found[i]];
        if (s.id == self) continue;
        Pair pair{s.id, tick, 0, 0};
        if (place[s.id] != kNone) pair = thief.pairs[place[s.id]];
        place[s.id] = kNone;
        const std::uint64_t mine = std::uint64_t{t} << kRankBits | thief.next.size();
        thief.next.push_back(pair);
        if (pair.knownUntil > tick) continue;
        if (options_.wallsStay && pair.wall != 0 && pair.since >= movedAt_[s.id] && pair.since >= movedAt_[self]) continue;
        const bool near = lengthSquared(s.position - player) <= kNearPlayer * kNearPlayer;
        std::uint64_t first = s.id;
        if (options_.order == SenseOrder::Nearest) first = std::uint64_t{!near} << 32 | pair.since;
        if (options_.order == SenseOrder::Deadline) first = pair.since + (near ? kNearWait : kFarWait);
        thief.asks.push_back(first << kPlaceBits | mine);
    }
    // ...then the others who still remember.
    for (const Pair& pair : thief.pairs) {
        if (place[pair.viewer] == kNone) continue;
        place[pair.viewer] = kNone;
        if (pair.knownUntil > tick) thief.next.push_back(pair);
    }
    std::swap(thief.pairs, thief.next);
}

std::uint64_t Perception::stateHash() const {
    Fnv1a64 h;
    for (const Thief& thief : of_) {
        for (const Pair& p : thief.pairs) {
            h.u32(p.viewer);
            h.u32(p.since);
            h.u32(p.knownUntil);
            h.u32(p.wall);
        }
        h.u32(kNone);
    }
    for (const Listener& l : listeners_) {
        h.u32(l.shoutTick);
        h.u32(l.id);
    }
    return h.value();
}

} // namespace throng::village
