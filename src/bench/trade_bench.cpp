#include "bench/bench.h"
#include "core/clock.h"
#include "core/rng.h"
#include "core/stats.h"
#include "sim/village/economy.h"
#include "sim/village/mind.h"
#include "sim/village/village_sim.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace throng {

namespace {

using namespace village;

constexpr std::uint32_t kCountedFrom = 10; // the first days are not counted: everybody starts with the same purse and a full pantry
constexpr std::uint32_t kShockDays = 10;

EconomyOptions economyOf(const Options& o) {
    EconomyOptions e;
    e.villages = o.tradeVillages;
    e.people = o.scenario.agentCount;
    e.seed = o.scenario.seed;
    e.threads = o.run.threads;
    e.caravans = o.tradeCaravans;
    e.changers = o.tradeChangers;
    e.fixedPrices = o.tradeFixed;
    if (o.tradeShock > 0) {
        e.shockFrom = o.tradeShock;
        e.shockTo = o.tradeShock + kShockDays;
    }
    return e;
}

// Real villages, one for each of the economy, that nobody watches. They do not know about the economy: what people there live is
// what counts, a meal that they cannot pay for does not make them hungrier.
class LivedVillages {
public:
    explicit LivedVillages(const Options& o) : jobs_(o.run.threads), people_(o.scenario.agentCount) {
        RunOptions run = o.run;
        run.threads = 1;
        run.away = true;
        for (std::uint32_t v = 0; v < o.tradeVillages; ++v) {
            ScenarioConfig scenario = o.scenario;
            scenario.seed = o.scenario.seed * 1000 + v; // as World does (sim/village/world.h)
            villages_.push_back(std::make_unique<VillageSimulation>(scenario, run, MindKind::Utility));
        }
        lived_.resize(std::size_t{o.tradeVillages} * people_);
        eating_.resize(lived_.size());
    }
    std::span<const Economy::Lived> minute() {
        jobs_.run(static_cast<std::uint32_t>(villages_.size()), [&](std::uint32_t v, std::uint32_t) {
            VillageSimulation& village = *villages_[v];
            for (std::uint32_t t = 0; t < kTicksPerMinute; ++t) village.step();
            for (std::uint32_t id = 0; id < people_; ++id) {
                const std::size_t i = std::size_t{v} * people_ + id;
                const bool there = village.arrived(id), eats = there && village.action(id) == Action::Eat;
                lived_[i] = {there && village.action(id) == Action::Work, eating_[i] != 0 && !eats};
                eating_[i] = eats;
            }
        });
        return lived_;
    }

private:
    JobSystem jobs_;
    std::uint32_t people_;
    std::vector<std::unique_ptr<VillageSimulation>> villages_;
    std::vector<Economy::Lived> lived_;
    std::vector<std::uint8_t> eating_;
};

// 0: everybody has the same; 1: one person has everything.
double gini(std::vector<std::int64_t> purses) {
    std::sort(purses.begin(), purses.end());
    double sum = 0, weighted = 0;
    for (std::size_t i = 0; i < purses.size(); ++i) {
        sum += static_cast<double>(purses[i]);
        weighted += static_cast<double>(purses[i]) * static_cast<double>(i + 1);
    }
    const auto n = static_cast<double>(purses.size());
    return sum > 0 ? 2 * weighted / (n * sum) - (n + 1) / n : 0;
}

int appendRow(const std::string& path, const std::string& header, const std::string& row, std::ostream& out, std::ostream& err) {
    out << header << '\n' << row << '\n';
    if (path.empty()) return 0;
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !std::filesystem::exists(path);
    std::ofstream f(path, std::ios::app);
    if (!f) {
        err << "cannot write " << path << '\n';
        return 2;
    }
    if (fresh) f << header << '\n';
    f << row << '\n';
    return 0;
}

} // namespace

int runTradeReport(const Options& o, std::ostream& out, std::ostream& err) {
    Economy economy(economyOf(o));
    std::unique_ptr<LivedVillages> lived;
    if (o.tradeLived) {
        try {
            lived = std::make_unique<LivedVillages>(o);
        } catch (const std::invalid_argument& e) {
            err << "--trade-lived: " << e.what() << '\n';
            return 2;
        }
        while (economy.minute() < kStartMinute) economy.step(); // the villages start at 4:00; before that nobody works nor eats
    }
    std::ofstream prices;
    if (!o.ticksCsv.empty()) {
        const auto parent = std::filesystem::path(o.ticksCsv).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        prices.open(o.ticksCsv);
        if (!prices) {
            err << "cannot write " << o.ticksCsv << '\n';
            return 2;
        }
        prices << "day,village,good,price,stock,workers\n"; // price: mean of the 24 hours; stock and workers: at the end of the day
    }

    std::uint32_t checks = 0;
    std::string wrong;
    std::vector<std::int64_t> sums(std::size_t{o.tradeVillages} * kGoods);
    std::uint64_t carriedBefore = 0;
    for (std::uint32_t day = 0; day < o.tradeDays && wrong.empty(); ++day) {
        std::fill(sums.begin(), sums.end(), 0);
        if (o.tradeForge && day == 5) economy.forgeCoin();
        if (day == kCountedFrom) {
            economy.countMeals();
            carriedBefore = economy.carried();
        }
        while (economy.day() == day && wrong.empty()) {
            if (lived) economy.step(lived->minute());
            else economy.step();
            if (economy.minute() % 60 != 0) continue;
            wrong = economy.check();
            ++checks;
            for (std::uint32_t v = 0; v < o.tradeVillages; ++v)
                for (std::uint32_t g = 0; g < kGoods; ++g) sums[std::size_t{v} * kGoods + g] += economy.price(v, static_cast<Good>(g));
        }
        for (std::uint32_t v = 0; v < o.tradeVillages && prices.is_open(); ++v) {
            for (std::uint32_t g = 0; g < kGoods; ++g) {
                const Good good = static_cast<Good>(g);
                prices << day + 1 << ',' << v << ',' << goodName(good) << ',' << static_cast<double>(sums[std::size_t{v} * kGoods + g]) / 24 << ','
                       << economy.stock(v, good) / kUnit << ',' << economy.workers(v, good) << '\n';
            }
        }
    }
    const Economy::Meals meals = economy.meals();
    std::ostringstream row;
    row << o.tradeVillages << ',' << o.scenario.agentCount << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << o.tradeCaravans << ','
        << o.tradeFixed << ',' << o.tradeShock << ',' << o.tradeLived << ',' << economy.day() << ',' << checks << ',' << (wrong.empty() ? "none" : wrong) << ','
        << meals.taken << ',' << meals.missed << ',' << meals.longestFast << ',' << (economy.carried() - carriedBefore) / kUnit << ',' << gini(economy.purses()) << ','
        << std::hex << std::setw(16) << std::setfill('0') << economy.stateHash();
    const int written = appendRow(o.summaryCsv, "villages,people_each,seed,threads,label,caravans,fixed_prices,shock_after,lived,days,checks,wrong,"
                                                "meals_taken,meals_missed,longest_fast,carried,gini,final_state", row.str(), out, err);
    return written != 0 ? written : wrong.empty() ? 0 : 1;
}

int runTradeCost(const Options& o, std::ostream& out, std::ostream& err) {
    Economy economy(economyOf(o));
    while (economy.day() < kCountedFrom) economy.step();
    std::vector<std::int64_t> ns(o.ticks);
    for (std::int64_t& n : ns) {
        const std::int64_t start = nowNs();
        economy.step();
        n = nowNs() - start;
    }
    const TickStats stats = computeStats(ns);
    std::ostringstream row;
    row << o.tradeVillages << ',' << o.scenario.agentCount << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.label << ',' << o.ticks << ',' << stats.medianUs
        << ',' << stats.p99Us << ',' << stats.maxUs << ',' << std::hex << std::setw(16) << std::setfill('0') << economy.stateHash();
    return appendRow(o.summaryCsv, "villages,people_each,seed,threads,label,steps,step_median_us,step_p99_us,step_max_us,final_state", row.str(), out, err);
}

} // namespace throng
