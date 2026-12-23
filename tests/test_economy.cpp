#include "sim/village/economy.h"

#include <doctest/doctest.h>

#include <vector>

using namespace throng::village;

namespace {

EconomyOptions small(std::uint32_t threads = 1) {
    EconomyOptions o;
    o.villages = 4;
    o.people = 600;
    o.seed = 7;
    o.threads = threads;
    o.caravans = 4;
    return o;
}

} // namespace

TEST_CASE("economy: nothing comes from nowhere, and people eat") {
    Economy economy(small());
    while (economy.day() < 20) {
        economy.step();
        if (economy.minute() % 60 == 0) REQUIRE(economy.check() == "");
    }
    const Economy::Meals meals = economy.meals();
    CHECK(meals.taken + meals.missed == 20u * 3 * 4 * 600);
    CHECK(meals.missed * 100 <= meals.taken);
    CHECK(economy.carried() > 0);
}

TEST_CASE("economy: a coin from nowhere is found") {
    Economy economy(small());
    for (int m = 0; m < 600; ++m) economy.step();
    REQUIRE(economy.check() == "");
    economy.forgeCoin();
    CHECK(economy.check() == "1 coins from nowhere");
    for (int m = 0; m < 600; ++m) economy.step();
    CHECK(economy.check() == "1 coins from nowhere");
}

TEST_CASE("economy: same bits for any number of threads") {
    Economy one(small(1)), two(small(2)), six(small(6));
    while (one.day() < 8) {
        one.step();
        two.step();
        six.step();
        if (one.minute() % 60 != 0) continue;
        REQUIRE(two.stateHash() == one.stateHash());
        REQUIRE(six.stateHash() == one.stateHash());
    }
}

TEST_CASE("economy: people work and eat when the simulated ones do") {
    const EconomyOptions options = small();
    Economy economy(options);
    std::vector<Economy::Lived> lived(std::size_t{options.villages} * options.people);
    while (economy.day() < 1) economy.step(lived);
    CHECK(economy.meals().taken == 0); // nobody ate
    const std::int64_t before = economy.stock(1, Good::Grain);

    for (std::uint32_t id = 0; id < options.people; ++id) lived[options.people + id].worked = true; // an hour in village 1
    for (int m = 0; m < 60; ++m) economy.step(lived);
    CHECK(economy.stock(1, Good::Grain) != before);
    lived.assign(lived.size(), {});
    lived[5].ate = true;
    economy.step(lived);
    CHECK(economy.meals().taken == 1);
    CHECK(economy.check() == "");
}

TEST_CASE("economy: a bad harvest only touches the village where it happens") {
    EconomyOptions options = small();
    options.caravans = 0; // or the others would feel it too
    Economy good(options);
    options.shockFrom = 2;
    options.shockTo = 6;
    Economy bad(options);
    while (good.day() < 6) {
        good.step();
        bad.step();
    }
    CHECK(bad.stock(0, Good::Grain) < good.stock(0, Good::Grain));
    for (std::uint32_t v = 1; v < options.villages; ++v)
        for (std::uint32_t g = 0; g < kGoods; ++g) CHECK(bad.stock(v, static_cast<Good>(g)) == good.stock(v, static_cast<Good>(g)));
}
