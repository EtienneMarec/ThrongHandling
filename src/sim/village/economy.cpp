#include "sim/village/economy.h"

#include "core/rng.h"
#include "sim/common/steering.h"
#include "sim/village/mind.h"

#include <algorithm>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kTalent = 60, kFirstTrade = 61, kStart = 62, kThink = 63, kRoad = 64;

struct Recipe {
    std::int64_t output; // hundredths of a unit in an hour of work, with a talent of 100
    std::array<std::int64_t, kGoods> inputs; // hundredths of a unit for each unit made
    std::int64_t firstPrice; // coins; merchants take it from there
    std::uint32_t firstShare; // people out of 100 at the start
};
// Prices and trades of the start: close to where the villages settle, or the first month is a crisis.
constexpr std::array<Recipe, kGoods> kRecipes = {{
    {120, {}, 800, 37},                          // grain
    {150, {}, 400, 7},                           // wood
    {150, {}, 350, 8},                           // ore
    {300, {100, 0, 0, 0, 0, 0}, 1250, 13},       // bread: grain
    {60, {0, 100, 100, 0, 0, 0}, 2350, 18},      // tools: wood, ore
    {60, {100, 0, 0, 0, 10, 0}, 2600, 17},       // clothes: wool, counted as grain, and a bit of a tool
}};

constexpr std::int64_t kMeal = 100;           // of bread
constexpr std::int64_t kPantry = 9 * kMeal;   // what people like to have at home: three days
constexpr std::int64_t kCupboard = 1000 * kUnit; // tools or clothes at home, at most
constexpr std::int64_t kFirstPurse = 50'000;  // coins: a week of work
constexpr std::int64_t kSpread = 5;           // %: merchants buy for less than they sell
constexpr std::int64_t kStockDays = 8;        // of demand that merchants want to have
constexpr std::int64_t kFullShop = 3;         // they buy nothing above so many times that
constexpr std::int64_t kFastest = 200;        // ten-thousandths: the most a price moves in an hour
constexpr std::int64_t kUsualHours = 960;     // how slowly the usual price follows: forty days
constexpr std::int64_t kDamping = 2;          // how much a stock that goes up or down counts, next to how high it is
constexpr std::int64_t kLeisure = 25;         // one part out of so many of the purse for tools, and for clothes, each day
constexpr std::uint32_t kPoorAsk = 5;         // so many times more often than the others
constexpr std::uint32_t kTryEvery = 20;       // one thought out of so many leads to any trade
constexpr std::int64_t kWear = 10;            // one part out of so many of the tools and clothes at home, each day
constexpr std::int64_t kCaravanLoad = 300 * kUnit;
constexpr std::int64_t kCaravanPurse = 1'000'000;
constexpr std::int64_t kShopDays = 3;         // money that a merchant keeps: so many days of demand

// Rounded up for the one who pays a merchant, down for the merchant who pays: nobody can win by trading crumbs.
constexpr std::int64_t costOf(std::int64_t quantity, std::int64_t price) { return (quantity * price + kUnit - 1) / kUnit; }
constexpr std::int64_t paidFor(std::int64_t quantity, std::int64_t offer) { return quantity * offer / kUnit; }

} // namespace

const char* goodName(Good good) {
    constexpr const char* kNames[kGoods] = {"grain", "wood", "ore", "bread", "tools", "clothes"};
    return kNames[static_cast<std::size_t>(good)];
}

std::int64_t Economy::Shop::target() const { return std::max<std::int64_t>(demand * kStockDays, 10 * kUnit); }
std::int64_t Economy::Shop::needed() const { return std::max<std::int64_t>(0, target() - stock) + demand * kShopDays; }

Economy::Economy(const EconomyOptions& options) : options_(options), jobs_(options.threads), villages_(options.villages) {
    const std::uint64_t seed = options.seed;
    for (std::uint32_t v = 0; v < options.villages; ++v) {
        Settlement& s = villages_[v];
        for (std::uint32_t g = 0; g < kGoods; ++g) {
            // Raw goods depend on the place, crafts much less.
            const std::uint32_t spread = g < 3 ? 101 : 21;
            s.talent[g] = 100 - spread / 2 + static_cast<std::uint32_t>(rng::bits(seed, v, g, steer::kVillageBase + kTalent) % spread);
        }
        s.people.resize(options.people);
        for (std::uint32_t id = 0; id < options.people; ++id) {
            Person& p = s.people[id];
            p.purse = kFirstPurse;
            p.bread = kPantry;
            p.tools = p.clothes = 2 * kUnit;
            p.workStart = static_cast<std::uint16_t>(420 + rng::bits(seed, id, v, steer::kVillageBase + kStart) % 121);
            auto draw = static_cast<std::uint32_t>(rng::bits(seed, id, v, steer::kVillageBase + kFirstTrade) % 100);
            while (draw >= kRecipes[p.trade].firstShare) draw -= kRecipes[p.trade++].firstShare;
        }
        for (std::uint32_t g = 0; g < kGoods; ++g) {
            Shop& shop = s.shops[g];
            shop.price = kRecipes[g].firstPrice;
            shop.usual = shop.price * kUsualHours;
            shop.offer = shop.price * (100 - kSpread) / 100;
            shop.demand = static_cast<std::int64_t>(options.people) * kRecipes[g].firstShare * 8 * kRecipes[g].output / 100;
            shop.stock = shop.target();
            shop.dayStock.fill(shop.stock);
            shop.purse = costOf(shop.demand, shop.price) * kShopDays;
        }
    }
    for (std::uint32_t v = 0; v < options.villages; ++v) {
        for (std::uint32_t k = 0; k < options.caravans && options.villages > 1; ++k) {
            Caravan c;
            c.purse = kCaravanPurse;
            c.home = c.at = v;
            c.arrival = 1 + (k * 1440) / options.caravans;
            c.known.assign(std::size_t{options.villages} * kGoods, 0);
            caravans_.push_back(std::move(c));
        }
    }
    for (const Settlement& s : villages_) {
        for (const Person& p : s.people) {
            coins_ += p.purse;
            goodsAtStart_[index(Good::Bread)] += p.bread;
            goodsAtStart_[index(Good::Tools)] += p.tools;
            goodsAtStart_[index(Good::Clothes)] += p.clothes;
        }
        for (std::uint32_t g = 0; g < kGoods; ++g) {
            coins_ += s.shops[g].purse;
            goodsAtStart_[g] += s.shops[g].stock;
        }
    }
    for (const Caravan& c : caravans_) coins_ += c.purse;
}

std::int64_t Economy::sellTo(Shop& shop, std::int64_t& purse, std::int64_t quantity) {
    quantity = std::min(quantity, shop.target() * kFullShop - shop.stock);
    if (quantity <= 0) return 0;
    if (paidFor(quantity, shop.offer) > shop.purse) quantity = shop.purse * kUnit / shop.offer;
    const std::int64_t paid = paidFor(quantity, shop.offer);
    if (quantity <= 0 || paid > shop.purse) return 0;
    shop.purse -= paid;
    purse += paid;
    shop.stock += quantity;
    return quantity;
}

std::int64_t Economy::buyFrom(Shop& shop, std::int64_t& purse, std::int64_t quantity) {
    quantity = std::min({quantity, shop.stock, purse * kUnit / shop.price});
    const std::int64_t cost = costOf(quantity, shop.price);
    if (quantity <= 0 || cost > purse) return 0;
    purse -= cost;
    shop.purse += cost;
    shop.stock -= quantity;
    shop.soldToday += quantity;
    return quantity;
}

std::uint32_t Economy::outputOf(std::uint32_t v, const Settlement& s, std::size_t trade) const {
    std::int64_t output = kRecipes[trade].output * s.talent[trade] / 100;
    if (v == 0 && trade == index(Good::Grain) && day() >= options_.shockFrom && day() < options_.shockTo) output /= 2;
    return static_cast<std::uint32_t>(output);
}

void Economy::step() { step({}); }

void Economy::step(std::span<const Lived> lived) {
    jobs_.run(options_.villages, [&](std::uint32_t v, std::uint32_t) {
        stepVillage(v, lived.empty() ? nullptr : lived.data() + std::size_t{v} * options_.people);
    });
    ++minute_;
    for (std::uint32_t id = 0; id < caravans_.size(); ++id)
        if (caravans_[id].arrival == minute_) arrive(id);
}

void Economy::stepVillage(std::uint32_t v, const Lived* lived) {
    Settlement& s = villages_[v];
    const std::uint32_t now = minute_ % kMinutesPerDay, hour = now / 60;
    if (now % 60 == 0) setPrices(s);
    if (now == 0) endDay(s);
    const auto count = static_cast<std::uint32_t>(s.people.size());
    for (std::uint32_t id = now % 60; id < count; id += 60) {
        Person& p = s.people[id];
        if (lived == nullptr && onShift(now, p.workStart)) work(v, s, p);
        if (lived == nullptr && (hour == 7 || hour == 12 || hour == 19)) eat(s, p);
        if (hour == 18) buyForHome(s, p);
        if (hour == 21) thinkOfTrade(v, s, id);
        if (hour == 3) {
            wear(s, p);
            p.earned = 0;
        }
    }
    for (std::uint32_t id = 0; lived != nullptr && id < count; ++id) {
        Person& p = s.people[id];
        if (lived[id].worked && ++p.worked == 60) {
            p.worked = 0;
            work(v, s, p);
        }
        if (lived[id].ate) eat(s, p);
    }
}

// An hour: buys what it takes, makes, sells. Nobody works at a loss, nor for a merchant who has no more room or money.
void Economy::work(std::uint32_t v, Settlement& s, Person& p) const {
    const Recipe& recipe = kRecipes[p.trade];
    Shop& mine = s.shops[p.trade];
    std::int64_t quantity = std::min<std::int64_t>(outputOf(v, s, p.trade), mine.target() * kFullShop - mine.stock);
    quantity = std::min(quantity, mine.purse * kUnit / mine.offer);
    std::int64_t each = 0; // coins of inputs for a unit
    for (std::size_t g = 0; g < kGoods; ++g) {
        if (recipe.inputs[g] == 0) continue;
        each += costOf(recipe.inputs[g], s.shops[g].price);
        quantity = std::min(quantity, s.shops[g].stock * kUnit / recipe.inputs[g]);
    }
    if (each >= mine.offer) return;
    if (each > 0) quantity = std::min(quantity, p.purse * kUnit / each - 1);
    if (quantity <= 0) return;
    const std::int64_t before = p.purse;
    for (std::size_t g = 0; g < kGoods; ++g)
        if (recipe.inputs[g] > 0) s.used[g] += buyFrom(s.shops[g], p.purse, (quantity * recipe.inputs[g] + kUnit - 1) / kUnit);
    s.made[p.trade] += sellTo(mine, p.purse, quantity);
    p.earned += p.purse - before;
}

void Economy::buyForHome(Settlement& s, Person& p) const {
    p.bread += static_cast<std::int32_t>(buyFrom(s.shops[index(Good::Bread)], p.purse, kPantry - p.bread));
    const std::int64_t each = p.purse / kLeisure;
    const auto buy = [&](Good good, std::int32_t& have) {
        Shop& shop = s.shops[index(good)];
        have += static_cast<std::int32_t>(buyFrom(shop, p.purse, std::min(each * kUnit / shop.price, kCupboard - have)));
    };
    buy(Good::Tools, p.tools);
    buy(Good::Clothes, p.clothes);
}

void Economy::eat(Settlement& s, Person& p) const {
    // Nothing left at home: to the merchant, if they can.
    if (p.bread < kMeal) p.bread += static_cast<std::int32_t>(buyFrom(s.shops[index(Good::Bread)], p.purse, kMeal - p.bread));
    if (p.bread < kMeal) {
        ++s.meals.missed;
        p.fast = static_cast<std::uint8_t>(std::min(255, p.fast + 1));
        s.meals.longestFast = std::max<std::uint32_t>(s.meals.longestFast, p.fast);
        return;
    }
    p.bread -= static_cast<std::int32_t>(kMeal);
    p.fast = 0;
    s.used[index(Good::Bread)] += kMeal;
    ++s.meals.taken;
}

void Economy::wear(Settlement& s, Person& p) const {
    const auto use = [&](Good good, std::int32_t& have) {
        const auto lost = static_cast<std::int32_t>(have / kWear);
        have -= lost;
        s.used[index(good)] += lost;
    };
    use(Good::Tools, p.tools);
    use(Good::Clothes, p.clothes);
}

// A few people a day hear of one of the trades, and may take it if it brought more, these last days, than they made today: the more it
// did, the more likely. Prices are not enough to choose: they promise a lot where there is nothing left to work with. If everybody took the
// best trade, there would soon be too many people in it. Those who have nearly nothing left think more often. Now and then somebody
// tries a trade without a reason, so that none is lost for good.
void Economy::thinkOfTrade(std::uint32_t v, Settlement& s, std::uint32_t id) const {
    const std::uint64_t random = rng::bits(options_.seed, id, day(), steer::kVillageBase + kThink + (v << 8));
    Person& p = s.people[id];
    const bool poor = p.purse < 2 * 3 * costOf(kMeal, s.shops[index(Good::Bread)].price); // less than two days of bread
    if (random % 1000 >= options_.changers * (poor ? kPoorAsk : 1)) return;
    const bool tries = (random >> 20) % kTryEvery == 0;
    const auto trade = static_cast<std::uint8_t>((random >> 28) % kGoods);
    const std::int64_t gain = s.wages[trade] - p.earned;
    if (!tries && (gain <= 0 || static_cast<std::int64_t>((random >> 32) % 1000) * s.wages[trade] >= gain * 1000)) return;
    std::int64_t inputs = 0; // for an hour: they need the money first
    for (std::size_t g = 0; g < kGoods; ++g) inputs += costOf(kRecipes[trade].output * kRecipes[trade].inputs[g] / kUnit, s.shops[g].price);
    if (inputs <= p.purse) p.trade = trade;
}

void Economy::setPrices(Settlement& s) const {
    const std::size_t hourOf = minute_ / 60 % 24;
    for (Shop& shop : s.shops) {
        const std::int64_t target = shop.target();
        // A merchant without the money to fill the shop again pays less: otherwise the shop stays empty and the price goes up for ever.
        const std::int64_t refill = std::max<std::int64_t>(1, costOf(shop.needed(), shop.price));
        shop.offer = std::max<std::int64_t>(1, shop.price * (100 - kSpread) / 100 * std::min(refill, shop.purse) / refill);
        if (options_.fixedPrices) continue;
        // The usual price when the stock is the target and does not move, from half of it to twice as much. Looking only at the stock,
        // without where it goes, the price comes too late: everybody goes to a trade, then everybody leaves it.
        const std::int64_t daily = (shop.stock - shop.dayStock[hourOf]) * 100 / std::max<std::int64_t>(1, shop.demand);
        shop.dayStock[hourOf] = shop.stock;
        const std::int64_t wanted = shop.usual / kUsualHours * std::clamp<std::int64_t>(200 - 100 * shop.stock / target - kDamping * daily, 50, 200) / 100;
        const std::int64_t most = std::max<std::int64_t>(1, shop.price * kFastest / 10'000);
        shop.price = std::max<std::int64_t>(1, shop.price + std::clamp(wanted - shop.price, -most, most));
        shop.usual += shop.price - shop.usual / kUsualHours;
    }
}

// Merchants follow the demand, and share out the money that they have no use for: they live in the village.
void Economy::endDay(Settlement& s) const {
    Amounts earned{}, workers{};
    for (const Person& p : s.people) {
        earned[p.trade] += p.earned;
        ++workers[p.trade];
    }
    for (std::size_t g = 0; g < kGoods; ++g) s.wages[g] = (s.wages[g] * 3 + earned[g] / std::max<std::int64_t>(1, workers[g])) / 4;
    const auto people = static_cast<std::int64_t>(s.people.size());
    for (Shop& shop : s.shops) {
        shop.demand = (shop.demand * 7 + shop.soldToday) / 8;
        shop.soldToday = 0;
        // They keep what it takes to fill the shop again, and some days of purchases.
        const std::int64_t each = (shop.purse - costOf(shop.needed(), shop.price)) / people;
        if (each <= 0) continue;
        for (Person& p : s.people) p.purse += each;
        shop.purse -= each * people;
    }
}

std::uint32_t Economy::roadMinutes(std::uint32_t from, std::uint32_t to) const {
    const std::uint32_t apart = from < to ? to - from : from - to;
    return std::min(apart, options_.villages - apart) * options_.hoursPerVillage * 60;
}

void Economy::arrive(std::uint32_t id) {
    Caravan& c = caravans_[id];
    Settlement& here = villages_[c.at];
    if (c.load > 0) {
        const std::int64_t sold = sellTo(here.shops[index(c.good)], c.purse, c.load);
        c.load -= sold;
        carried_ += static_cast<std::uint64_t>(sold);
    }
    for (std::uint32_t g = 0; g < kGoods; ++g) c.known[c.at * kGoods + g] = here.shops[g].offer;
    if (c.at == c.home && c.purse > 2 * kCaravanPurse) {
        const auto people = static_cast<std::int64_t>(here.people.size());
        const std::int64_t each = (c.purse - kCaravanPurse) / people;
        for (Person& p : here.people) p.purse += each;
        c.purse -= each * people;
    }

    // The trip that brings the most coins per hour, with the prices of the last visit.
    std::int64_t best = 0;
    std::uint32_t to = c.at;
    std::size_t good = index(c.good);
    for (std::uint32_t v = 0; v < options_.villages; ++v) {
        if (v == c.at) continue;
        const std::int64_t minutes = std::max(1u, roadMinutes(c.at, v));
        for (std::size_t g = 0; g < kGoods; ++g) {
            const std::int64_t there = c.known[v * kGoods + g];
            if (there == 0 || (c.load > 0 && g != index(c.good))) continue;
            const Shop& shop = here.shops[g];
            const std::int64_t quantity = c.load > 0 ? c.load : std::min({kCaravanLoad, shop.stock / 4, c.purse * kUnit / shop.price});
            const std::int64_t gain = (paidFor(quantity, there) - (c.load > 0 ? 0 : costOf(quantity, shop.price))) * 60 / minutes;
            if (gain <= best) continue;
            best = gain;
            to = v;
            good = g;
        }
    }
    if (best > 0 && c.load == 0) {
        c.good = static_cast<Good>(good);
        c.load = buyFrom(here.shops[good], c.purse, std::min(kCaravanLoad, here.shops[good].stock / 4));
    }
    if (to == c.at) { // nothing to gain that it knows of: has a look at a neighbor
        const bool next = rng::bits(options_.seed, id, minute_, steer::kVillageBase + kRoad) % 2 == 0;
        to = (c.at + (next ? 1 : options_.villages - 1)) % options_.villages;
    }
    c.arrival = minute_ + std::max(1u, roadMinutes(c.at, to));
    c.at = to;
}

std::uint32_t Economy::workers(std::uint32_t village, Good good) const {
    const auto& people = villages_[village].people;
    return static_cast<std::uint32_t>(std::count_if(people.begin(), people.end(), [&](const Person& p) { return p.trade == index(good); }));
}

Economy::Meals Economy::meals() const {
    Meals all;
    for (const Settlement& s : villages_) {
        all.taken += s.meals.taken;
        all.missed += s.meals.missed;
        all.longestFast = std::max(all.longestFast, s.meals.longestFast);
    }
    return all;
}

void Economy::countMeals() {
    for (Settlement& s : villages_) s.meals = {};
}

std::vector<std::int64_t> Economy::purses() const {
    std::vector<std::int64_t> all;
    for (const Settlement& s : villages_)
        for (const Person& p : s.people) all.push_back(p.purse);
    return all;
}

std::string Economy::check() const {
    std::int64_t coins = 0;
    Amounts have{}, expected = goodsAtStart_;
    bool negative = false;
    for (const Settlement& s : villages_) {
        for (const Person& p : s.people) {
            coins += p.purse;
            have[index(Good::Bread)] += p.bread;
            have[index(Good::Tools)] += p.tools;
            have[index(Good::Clothes)] += p.clothes;
            negative = negative || p.purse < 0 || p.bread < 0 || p.tools < 0 || p.clothes < 0;
        }
        for (std::size_t g = 0; g < kGoods; ++g) {
            coins += s.shops[g].purse;
            have[g] += s.shops[g].stock;
            expected[g] += s.made[g] - s.used[g];
            negative = negative || s.shops[g].purse < 0 || s.shops[g].stock < 0;
        }
    }
    for (const Caravan& c : caravans_) {
        coins += c.purse;
        have[index(c.good)] += c.load;
        negative = negative || c.purse < 0 || c.load < 0;
    }
    if (negative) return "somebody has less than nothing";
    if (coins != coins_) return std::to_string(coins - coins_) + " coins from nowhere";
    for (std::size_t g = 0; g < kGoods; ++g)
        if (have[g] != expected[g]) return std::to_string(have[g] - expected[g]) + " hundredths of " + goodName(static_cast<Good>(g)) + " from nowhere";
    return {};
}

std::uint64_t Economy::stateHash() const {
    Fnv1a64 h;
    const auto add = [&](std::int64_t v) {
        h.u32(static_cast<std::uint32_t>(v));
        h.u32(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v) >> 32));
    };
    for (const Settlement& s : villages_) {
        for (const Person& p : s.people)
            for (const std::int64_t v : {p.purse, std::int64_t{p.bread}, std::int64_t{p.tools}, std::int64_t{p.clothes}, std::int64_t{p.trade}, std::int64_t{p.fast}, std::int64_t{p.worked}, p.earned}) add(v);
        for (const Shop& shop : s.shops)
            for (const std::int64_t v : {shop.price, shop.usual, shop.offer, shop.stock, shop.purse, shop.soldToday, shop.demand}) add(v);
        for (const Shop& shop : s.shops)
            for (const std::int64_t v : shop.dayStock) add(v);
        for (const std::int64_t v : s.wages) add(v);
    }
    for (const Caravan& c : caravans_) {
        for (const std::int64_t v : {c.purse, c.load, std::int64_t{c.at}, std::int64_t{c.arrival}, static_cast<std::int64_t>(c.good)}) add(v);
        for (const std::int64_t v : c.known) add(v);
    }
    return h.value();
}

} // namespace throng::village
