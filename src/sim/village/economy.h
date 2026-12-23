#pragma once

#include "core/fingerprint.h"
#include "sim/common/job_system.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Track B5: villages where people produce, sell, buy, eat and change trade, and caravans between them. Nobody sets a price: a
// merchant raises it when the stock is low and lowers it when it is high.
//
// Everything is counted in integers, so that nothing is lost in a rounding:
//   - money, in coins, never made nor destroyed: what somebody pays is what somebody else gets;
//   - goods, in hundredths of a unit: made by work, used up by meals, wear and other work, and counted each time.
// check() adds everything up and compares.
//
// Time: one step is a minute of the village. In each of them, one person out of 60 does what they do in an hour. Villages are
// independent within a step (one task each); caravans, the only link between them, come after, on one thread.

namespace throng::village {

enum class Good : std::uint8_t { Grain, Wood, Ore, Bread, Tools, Clothes };
inline constexpr std::uint32_t kGoods = 6;
const char* goodName(Good good);

inline constexpr std::int64_t kUnit = 100; // goods are counted in hundredths

struct EconomyOptions {
    std::uint32_t villages = 10, people = 10'000; // in each
    std::uint64_t seed = 1;
    std::uint32_t threads = 1;
    std::uint32_t caravans = 60;          // per village
    bool fixedPrices = false;             // a control: merchants keep the price of the first day
    std::uint32_t changers = 150;         // people out of 1,000 who think about another trade each day
    std::uint32_t hoursPerVillage = 7;    // on the road, from a village to the next one on the loop
    // Shock: the grain of village 0 gives half as much during these days (first, one after the last).
    std::uint32_t shockFrom = 0, shockTo = 0;
};

class Economy {
public:
    explicit Economy(const EconomyOptions& options);

    // What somebody of a simulated village did in the last minute (sim/village/village_sim.h).
    struct Lived {
        bool worked = false, ate = false; // ate: has finished a meal
    };

    void step(); // a minute, where everybody works eight hours and has three meals a day at the same hours
    // The same, but they work and eat when these people do: [village * people + number]. The rest of the day does not change.
    void step(std::span<const Lived> lived);
    std::uint32_t minute() const { return minute_; } // since midnight of the first day
    std::uint32_t day() const { return minute_ / 1440; }

    const EconomyOptions& options() const { return options_; }
    // Coins for a unit.
    std::int64_t price(std::uint32_t village, Good good) const { return villages_[village].shops[index(good)].price; }
    std::int64_t stock(std::uint32_t village, Good good) const { return villages_[village].shops[index(good)].stock; }
    std::uint32_t workers(std::uint32_t village, Good good) const; // people of this trade
    // Hundredths of what everybody makes on average in an hour, by good: what a village is good at.
    std::uint32_t talent(std::uint32_t village, Good good) const { return villages_[village].talent[index(good)]; }

    struct Meals {
        std::uint64_t taken = 0, missed = 0;
        std::uint32_t longestFast = 0; // meals missed in a row, the most by anybody
    };
    Meals meals() const;       // since the start, or the last countMeals()
    void countMeals();         // from now on
    std::vector<std::int64_t> purses() const; // of everyone, in order of village and number
    std::uint64_t carried() const { return carried_; }   // units brought by caravans since the start

    // Empty, or the first thing that does not add up.
    std::string check() const;
    std::uint64_t stateHash() const;

    // The control of check(): a coin from nowhere.
    void forgeCoin() { ++villages_[0].people[0].purse; }

private:
    static constexpr std::size_t index(Good good) { return static_cast<std::size_t>(good); }
    using Amounts = std::array<std::int64_t, kGoods>;

    struct Person {
        std::int64_t purse = 0;
        std::int64_t earned = 0; // coins from work today
        std::int32_t bread = 0, tools = 0, clothes = 0; // at home
        std::uint16_t workStart = 0; // minute of the day
        std::uint8_t trade = 0;
        std::uint8_t fast = 0;       // meals missed in a row
        std::uint8_t worked = 0;     // minutes, of the hour that they have started
    };
    // One merchant for each good.
    struct Shop {
        std::int64_t price = 0, offer = 0;  // coins for a unit: to buy it here, to sell it here
        std::int64_t usual = 0; // sum of the last prices, the old ones fading: what it is worth in general, times kUsualHours
        std::int64_t stock = 0, purse = 0;
        std::array<std::int64_t, 24> dayStock{}; // at each hour of the last day
        std::int64_t soldToday = 0, demand = 0; // demand: units a day, smoothed
        std::int64_t target() const;            // the stock they want
        std::int64_t needed() const;            // units that they want the money for
    };
    struct Settlement {
        std::vector<Person> people;
        std::array<Shop, kGoods> shops;
        std::array<std::uint32_t, kGoods> talent{};
        Amounts made{}, used{};
        Amounts wages{}; // by trade: coins that somebody makes of it in a day, on average, these last days
        Meals meals;
    };
    struct Caravan {
        std::int64_t purse = 0, load = 0;
        std::uint32_t home = 0, at = 0;  // at: where it is, or where it is going
        std::uint32_t arrival = 0;       // minute
        Good good = Good::Grain;
        std::vector<std::int64_t> known; // offers seen, [village * kGoods + good]; 0: never been there
    };

    void stepVillage(std::uint32_t v, const Lived* lived);
    void work(std::uint32_t v, Settlement& s, Person& p) const;
    void buyForHome(Settlement& s, Person& p) const;
    void eat(Settlement& s, Person& p) const;
    void wear(Settlement& s, Person& p) const;
    void thinkOfTrade(std::uint32_t v, Settlement& s, std::uint32_t id) const;
    void setPrices(Settlement& s) const;
    void endDay(Settlement& s) const;
    std::uint32_t outputOf(std::uint32_t v, const Settlement& s, std::size_t trade) const;
    void arrive(std::uint32_t id);
    std::uint32_t roadMinutes(std::uint32_t from, std::uint32_t to) const;
    // Both sides of a sale. Return the quantity, 0 if somebody lacks money, goods or room.
    static std::int64_t sellTo(Shop& shop, std::int64_t& purse, std::int64_t quantity);
    static std::int64_t buyFrom(Shop& shop, std::int64_t& purse, std::int64_t quantity);

    EconomyOptions options_;
    JobSystem jobs_;
    std::uint32_t minute_ = 0;
    std::vector<Settlement> villages_;
    std::vector<Caravan> caravans_;
    std::int64_t coins_ = 0; // all of them, at the start
    Amounts goodsAtStart_{};
    std::uint64_t carried_ = 0;
};

} // namespace throng::village
