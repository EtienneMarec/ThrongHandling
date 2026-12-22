#include "core/rng.h"
#include "sim/village/talk_rules.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

using namespace throng;
using namespace throng::village;

namespace {

// The rule given by the three pickers, after checking that they agree.
std::uint32_t agreed(const RuleBook& book, const Context& context, std::uint64_t random) {
    const std::uint32_t rule = ScanPicker(book).pick(context, random);
    CHECK(SortedPicker(book).pick(context, random) == rule);
    CHECK(BitPicker(book).pick(context, random) == rule);
    return rule;
}

bool allMet(const RuleBook& book, std::uint32_t rule, const Context& context) {
    const auto criteria = book.criteria(rule);
    return std::all_of(criteria.begin(), criteria.end(), [&](const Criterion& c) { return meets(context, c); });
}

} // namespace

TEST_CASE("talk rules: the rule with the most criteria wins, whatever their order") {
    RuleBook book;
    Context context{};
    CHECK(agreed(book, context, 7) == kNoRule);

    const Criterion friends{Fact::Affinity, 3, 4}, evening{Fact::Hour, 18, 23}, news{Fact::Topic, 2, 2};
    book.add(std::vector{news, friends, evening});
    CHECK(agreed(book, context, 7) == kNoRule);
    const std::uint32_t anything = book.add({});
    const std::uint32_t two = book.add(std::vector{friends, evening});
    const std::uint32_t one = book.add(std::vector{friends});
    CHECK(agreed(book, context, 7) == anything);
    context[static_cast<std::size_t>(Fact::Affinity)] = 3;
    CHECK(agreed(book, context, 7) == one);
    context[static_cast<std::size_t>(Fact::Hour)] = 23;
    CHECK(agreed(book, context, 7) == two);
    context[static_cast<std::size_t>(Fact::Topic)] = 2;
    CHECK(agreed(book, context, 7) == 0);
    context[static_cast<std::size_t>(Fact::Topic)] = 3;
    CHECK(agreed(book, context, 7) == two);
}

TEST_CASE("talk rules: ties are drawn, with the same chance for all") {
    RuleBook book;
    book.add({});
    for (int i = 0; i < 4; ++i) book.add(std::vector{Criterion{Fact::Place, 0, 1}});
    std::map<std::uint32_t, int> wins;
    for (std::uint32_t i = 0; i < 4000; ++i) ++wins[agreed(book, Context{}, rng::bits(1, i, 0, 0))];
    CHECK(wins.size() == 4);
    CHECK(wins.count(0) == 0);
    for (const auto& [rule, n] : wins) {
        CAPTURE(rule);
        CHECK(n > 850);
        CHECK(n < 1150);
    }
}

TEST_CASE("talk rules: a criterion that means nothing is refused") {
    RuleBook book;
    CHECK_THROWS_AS(book.add(std::vector{Criterion{Fact::Hour, 5, 4}}), std::invalid_argument);
    CHECK_THROWS_AS(book.add(std::vector{Criterion{Fact::Hour, 0, 24}}), std::invalid_argument);
    CHECK_THROWS_AS(book.add(std::vector{Criterion{Fact::Hour, 0, 4}, Criterion{Fact::Hour, 6, 8}}), std::invalid_argument);
    CHECK_THROWS_AS(book.add(std::vector{Criterion{Fact::Count, 0, 0}}), std::invalid_argument);
    CHECK(book.size() == 0);
}

TEST_CASE("talk rules: the three pickers give the same rule on random contexts") {
    // Around the limits of a word and of a block of 256 rules too.
    for (const std::uint32_t rules : {1u, 2u, 31u, 32u, 33u, 200u, 255u, 256u, 257u, 512u, 1000u, 10000u}) {
        const RuleBook book = makeUpRules(rules, rules);
        REQUIRE(book.size() == rules);
        const ScanPicker scan(book);
        const SortedPicker sorted(book);
        const BitPicker bits(book);
        std::uint32_t different = 0, wrong = 0, precise = 0;
        for (std::uint32_t id = 0; id < 4000; ++id) {
            const Context context = makeUpContext(book, id % 2 == 0, 9, id);
            const std::uint64_t random = rng::bits(3, id, 0, 0);
            const std::uint32_t rule = scan.pick(context, random);
            different += sorted.pick(context, random) != rule || bits.pick(context, random) != rule;
            if (rule == kNoRule || !allMet(book, rule, context)) ++wrong;
            else precise += book.criteria(rule).size() >= 4;
        }
        CAPTURE(rules);
        CHECK(different == 0);
        CHECK(wrong == 0);
        if (rules >= 200) CHECK(precise > 1000); // otherwise only vague rules would be compared
    }
}
