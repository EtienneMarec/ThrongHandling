#include "bench/bench.h"
#include "core/clock.h"
#include "core/stats.h"
#include "sim/nav/follow_path.h"
#include "sim/village/perception.h"
#include "sim/village/talk_events.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <ostream>
#include <sstream>
#include <vector>

namespace throng {

namespace {

using namespace village;

constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
constexpr std::uint32_t kStart = 8 * kHour; // noon: the village starts at 4:00
constexpr std::uint32_t kShortest = 30;     // ticks: half a second; whoever sees less may miss it

constexpr std::array<const char*, 4> kOrders = {"everything", "by id", "nearest", "deadline"};

std::unique_ptr<Simulation> villageAtNoon(const Options& o, VillageSimulation*& village, std::ostream& err) {
    auto sim = makeSimulation(o.impl, o.scenario, o.run);
    village = dynamic_cast<VillageSimulation*>(sim.get());
    if (village == nullptr) {
        err << "--sense-report and --sense-cost need a village version that decides\n";
        return nullptr;
    }
    while (village->tick() < kStart) village->step();
    return sim;
}

int appendRows(const std::string& path, const std::string& header, const std::string& rows, std::ostream& out, std::ostream& err) {
    out << header << rows;
    if (path.empty()) return 0;
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !std::filesystem::exists(path);
    std::ofstream f(path, std::ios::app);
    if (!f) {
        err << "cannot write " << path << '\n';
        return 2;
    }
    if (fresh) f << header;
    f << rows;
    return 0;
}

// Who sees which thief at this very tick, every pair tried: it shares nothing with Perception but the shape of the view and the ray.
class Truth {
public:
    Truth(const VillageSimulation& village, JobSystem& jobs, std::uint64_t seed, std::uint32_t thieves)
        : village_(village), jobs_(jobs), thieves_(pickThieves(seed, village.agentCount(), thieves)), headings_(village), seen_(thieves_.size()) {}
    void step() {
        for (std::uint32_t id = 0; id < village_.agentCount(); ++id) headings_.update(id);
        const Walkers& walkers = village_.walkers();
        jobs_.run(static_cast<std::uint32_t>(thieves_.size()), [&](std::uint32_t t, std::uint32_t) {
            const Vec2 at = walkers.position(thieves_[t]);
            seen_[t].clear();
            for (std::uint32_t id = 0; id < village_.agentCount(); ++id) {
                const Vec2 p = walkers.position(id);
                if (id != thieves_[t] && inView(headings_[id], at - p) && awake(village_, id) && nav::clearLine(village_.village().grid, p, at)) seen_[t].push_back(id);
            }
        });
    }
    const std::vector<std::uint32_t>& viewers(std::uint32_t thief) const { return seen_[thief]; }
    std::uint32_t count() const { return static_cast<std::uint32_t>(thieves_.size()); }

private:
    const VillageSimulation& village_;
    JobSystem& jobs_;
    std::vector<std::uint32_t> thieves_;
    Headings headings_;
    std::vector<std::vector<std::uint32_t>> seen_;
};

// One version against the truth. An episode starts when somebody who does not remember a thief could see them, and ends when they notice, or
// when they cannot any more.
class Judge {
public:
    Judge(const VillageSimulation& village, JobSystem& jobs, std::uint64_t seed, const SenseOptions& options, const Truth& truth)
        : options(options), village_(village), truth_(truth), sense_(village, jobs, seed, options), of_(truth.count()) {}

    void step(Vec2 player) {
        sense_.step(player);
        rays.push_back(sense_.rays());
        waiting.push_back(sense_.waiting());
        const std::uint32_t tick = village_.tick();
        auto notice = sense_.noticed().begin();
        const auto end = sense_.noticed().end();
        for (std::uint32_t t = 0; t < truth_.count(); ++t) {
            next_.clear();
            auto old = of_[t].begin();
            const auto leaveUpTo = [&](std::uint32_t viewer) { // out of view
                for (; old != of_[t].end() && old->viewer < viewer; ++old) {
                    if (old->knownUntil > tick) next_.push_back(*old);
                    else if (old->start != kNone) lose(*old, tick);
                }
            };
            for (const std::uint32_t id : truth_.viewers(t)) {
                leaveUpTo(id);
                for (; notice != end && notice->thief == t && notice->viewer < id; ++notice) ++wrong;
                Watch w{id, kNone, 0, false};
                if (old != of_[t].end() && old->viewer == id) w = *old++;
                if (w.knownUntil <= tick && w.start == kNone) {
                    w.start = tick;
                    w.near = lengthSquared(village_.walkers().position(id) - player) <= kNearPlayer * kNearPlayer;
                }
                if (notice != end && notice->thief == t && notice->viewer == id) {
                    if (w.start == kNone) ++wrong; // they remembered
                    else reaction[w.near].push_back(tick - w.start);
                    w.start = kNone;
                    w.knownUntil = tick + kRememberTicks;
                    ++notice;
                }
                next_.push_back(w);
            }
            leaveUpTo(kNone);
            for (; notice != end && notice->thief == t; ++notice) ++wrong;
            std::swap(of_[t], next_);
        }

        // Shouts: the same people as when everybody around is tried.
        Shout shout;
        if (shoutAt(village_, seed, tick, shout)) {
            for (std::uint32_t id = 0; id < village_.agentCount(); ++id) {
                const Vec2 p = village_.walkers().position(id);
                const float far = lengthSquared(p - shout.position);
                if (!awake(village_, id) || far > kHearRadius * kHearRadius) continue;
                if (far <= kHearThroughWall * kHearThroughWall || nav::clearLine(village_.village().grid, p, shout.position)) expected_.push_back({tick, id});
            }
        }
        for (const Perception::Heard& h : sense_.heard()) {
            const auto it = std::find_if(expected_.begin(), expected_.end(), [&](const Perception::Heard& e) { return e.shoutTick == h.shoutTick && e.listener == h.listener; });
            if (it == expected_.end()) {
                ++wrongShouts;
                continue;
            }
            hearing.push_back(tick - h.shoutTick);
            expected_.erase(it);
        }
    }
    void finish() {
        for (const auto& watches : of_)
            for (const Watch& w : watches)
                if (w.start != kNone) lose(w, village_.tick() + 1);
    }
    // Those of the last second may still be waiting for their ray.
    std::size_t shoutsMissed() const {
        return static_cast<std::size_t>(std::count_if(expected_.begin(), expected_.end(), [&](const Perception::Heard& h) { return h.shoutTick + 60 <= village_.tick(); }));
    }
    std::uint64_t stateHash() const { return sense_.stateHash(); }

    SenseOptions options;
    std::uint64_t seed = 0;
    std::vector<std::int64_t> rays, waiting, hearing;      // by tick, by tick, by shout heard
    std::array<std::vector<std::int64_t>, 2> reaction;     // ticks; [1]: near the player
    std::array<std::uint64_t, 2> missed{}, shortMissed{};  // episodes of half a second or more, and the others
    std::uint64_t wrong = 0, wrongShouts = 0;

private:
    struct Watch {
        std::uint32_t viewer, start, knownUntil;
        bool near;
    };
    void lose(const Watch& w, std::uint32_t tick) { ++(tick - w.start >= kShortest ? missed : shortMissed)[w.near]; }

    const VillageSimulation& village_;
    const Truth& truth_;
    Perception sense_;
    std::vector<std::vector<Watch>> of_; // by thief, ascending viewer
    std::vector<Watch> next_;
    std::vector<Perception::Heard> expected_;
};

std::int64_t rank(std::vector<std::int64_t> values, double percent) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    return percentileNearestRank(values, percent);
}

} // namespace

int runSenseReport(const Options& o, std::ostream& out, std::ostream& err) {
    VillageSimulation* village = nullptr;
    const auto sim = villageAtNoon(o, village, err);
    if (!sim) return 2;
    JobSystem jobs(o.run.threads);
    const Vec2 player{village->worldSide() * 0.5f, village->worldSide() * 0.5f};

    constexpr std::array kThieves = {20u, 100u, 500u};
    constexpr std::array kBudgets = {50u, 100u, 200u, 500u, 1000u, 2000u};
    std::vector<std::unique_ptr<Truth>> truths;
    std::vector<std::unique_ptr<Judge>> judges;
    for (const std::uint32_t thieves : kThieves) {
        truths.push_back(std::make_unique<Truth>(*village, jobs, o.scenario.seed, thieves));
        const auto add = [&](std::uint32_t budget, SenseOrder order, bool wallsStay) {
            judges.push_back(std::make_unique<Judge>(*village, jobs, o.scenario.seed, SenseOptions{thieves, budget, order, wallsStay}, *truths.back()));
            judges.back()->seed = o.scenario.seed;
        };
        add(0, SenseOrder::Everything, false);
        add(0, SenseOrder::Everything, true);
        for (const std::uint32_t budget : kBudgets)
            for (const SenseOrder order : {SenseOrder::ById, SenseOrder::Nearest, SenseOrder::Deadline})
                for (const bool wallsStay : {false, true})
                    if (thieves == 100 || (order == SenseOrder::Deadline && wallsStay)) add(budget, order, wallsStay);
    }
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        village->step();
        for (const auto& truth : truths) truth->step();
        for (const auto& judge : judges) judge->step(player);
    }

    std::ostringstream rows;
    for (const auto& judge : judges) {
        Judge& j = *judge;
        j.finish();
        rows << village->agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << o.ticks << ',' << j.options.thieves << ','
             << kOrders[static_cast<std::size_t>(j.options.order)] << ',' << j.options.wallsStay << ',' << j.options.raysPerTick << ',' << rank(j.rays, 50) << ',' << rank(j.rays, 99) << ',' << rank(j.rays, 100) << ','
             << rank(j.waiting, 50) << ',' << rank(j.waiting, 100) << ',' << j.wrong;
        for (const std::size_t near : {1u, 0u})
            rows << ',' << j.reaction[near].size() << ',' << j.missed[near] << ',' << j.shortMissed[near] << ',' << rank(j.reaction[near], 50) << ',' << rank(j.reaction[near], 95) << ','
                 << rank(j.reaction[near], 100);
        rows << ',' << j.hearing.size() << ',' << j.shoutsMissed() << ',' << j.wrongShouts << ',' << rank(j.hearing, 100) << ',' << std::hex << std::setw(16) << std::setfill('0')
             << j.stateHash() << std::dec << std::setfill(' ') << '\n';
    }
    return appendRows(o.summaryCsv, "agents,seed,threads,label,ticks,thieves,order,walls_stay,budget,rays_p50,rays_p99,rays_max,waiting_p50,waiting_max,wrong,"
                                    "near_noticed,near_missed,near_short_missed,near_ticks_p50,near_ticks_p95,near_ticks_max,"
                                    "far_noticed,far_missed,far_short_missed,far_ticks_p50,far_ticks_p95,far_ticks_max,"
                                    "heard,shouts_missed,shouts_wrong,hear_ticks_max,final_state\n", rows.str(), out, err);
}

int runSenseCost(const Options& o, std::ostream& out, std::ostream& err) {
    VillageSimulation* village = nullptr;
    const auto sim = villageAtNoon(o, village, err);
    if (!sim) return 2;
    SenseOptions options{o.senseThieves, o.senseRays, SenseOrder::Deadline, !o.senseEveryTick};
    for (std::size_t k = 0; k < kOrders.size(); ++k)
        if (o.senseOrder == kOrders[k]) options.order = static_cast<SenseOrder>(k);
    Perception sense(*village, *sim->jobSystem(), o.scenario.seed, options);
    const Vec2 player{village->worldSide() * 0.5f, village->worldSide() * 0.5f};
    std::vector<std::int64_t> senseNs(o.ticks), tickNs(o.ticks);
    for (std::uint32_t t = 0; t < o.ticks; ++t) {
        const std::int64_t start = nowNs();
        village->step();
        const std::int64_t between = nowNs();
        sense.step(player);
        const std::int64_t end = nowNs();
        senseNs[t] = end - between;
        tickNs[t] = end - start;
    }
    const TickStats s = computeStats(senseNs), whole = computeStats(tickNs);
    std::ostringstream row;
    row << village->agentCount() << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << o.ticks << ',' << o.senseThieves << ',' << o.senseOrder << ',' << !o.senseEveryTick << ',' << o.senseRays
        << ',' << s.medianUs << ',' << s.p99Us << ',' << s.maxUs << ',' << whole.medianUs << ',' << whole.p99Us << ',' << whole.maxUs << ',' << std::hex << std::setw(16)
        << std::setfill('0') << sense.stateHash() << '\n';
    return appendRows(o.summaryCsv, "agents,seed,threads,label,ticks,thieves,order,walls_stay,budget,sense_median_us,sense_p99_us,sense_max_us,tick_median_us,tick_p99_us,tick_max_us,final_state\n",
                      row.str(), out, err);
}

} // namespace throng
