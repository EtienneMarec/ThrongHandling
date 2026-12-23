#include "sim/village/talk_checker.h"
#include "sim/village/talk_inspect.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>
#include <future>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace throng;
using namespace throng::village;

namespace {

ScenarioConfig smallVillage(std::uint64_t seed) {
    ScenarioConfig s;
    s.agentCount = 900;
    s.density = 900.0f / (200.0f * 200.0f);
    s.seed = seed;
    return s;
}

// A rule for every topic, so that the file is complete.
std::string withRest(const std::string& rules) {
    std::string text = rules;
    for (const char* topic : {"greeting", "news", "reaction", "whotoldyou", "answer", "asknews", "nonews", "smalltalk", "reply", "goodbye"})
        text += std::string(topic) + " : ...\n";
    return text;
}

struct Day {
    std::vector<std::uint64_t> prints;
    std::uint64_t villageState = 0;
    TalkChecker::Counts counts;
    std::uint64_t noRule = 0;
    std::uint64_t cut = 0;          // goodbyes said to someone who was waiting for an answer, or before they could react
    std::uint32_t longest = 0;      // lines of a conversation
    std::uint64_t goodbyes = 0;
};

Day runDay(std::uint32_t threads, TalkOptions options, std::uint32_t minutes) {
    RunOptions o;
    o.threads = threads;
    o.pathBudget = 3000;
    VillageSimulation village(smallVillage(4), o, MindKind::Utility);
    Talk talk(village, parseTalkBook(villageTalkText()), 4, options);
    TalkChecker checker(village);
    Day day;
    std::map<std::uint32_t, std::pair<Topic, std::uint32_t>> spoken; // by conversation: the last topic, and how many lines
    while (village.tick() < minutes * kTicksPerMinute) {
        village.step();
        talk.step();
        checker.check(talk.events(), talk.lines(), talk.conversations());
        for (const Line& l : talk.lines()) {
            day.noRule += l.rule == kNoRule;
            auto& [last, count] = spoken[l.conversation];
            if (l.topic == Topic::Goodbye) {
                ++day.goodbyes;
                day.cut += count < 2 || (last != Topic::Greeting && last != Topic::Reaction && last != Topic::Reply && last != Topic::NoNews);
            }
            last = l.topic;
            day.longest = std::max(day.longest, ++count);
        }
        if (village.tick() % (10 * kTicksPerMinute) == 0) day.prints.push_back(talk.stateHash());
    }
    day.villageState = village.stateHash();
    day.counts = checker.counts();
    return day;
}

} // namespace

TEST_CASE("talk book: the file of the village is valid, and says what it means") {
    const TalkBook book = parseTalkBook(villageTalkText());
    CHECK(book.tones.size() == book.rules.size());
    REQUIRE(book.firstText.size() == book.rules.size() + 1);
    CHECK(book.firstText.back() == book.texts.size());
    CHECK(book.texts.size() >= 200);
    // Words that only a witness can say, in the lines where someone tells or reacts.
    for (std::uint32_t r = 0; r < book.rules.size(); ++r) {
        const auto criteria = book.rules.criteria(r);
        const auto topic = static_cast<Topic>(criteria.front().lo);
        bool claims = false;
        for (std::uint32_t t = book.firstText[r]; t < book.firstText[r + 1]; ++t)
            for (const char* words : {"I saw", "I was there", "I heard {who} "}) claims = claims || book.texts[t].find(words) != std::string::npos;
        if (!claims || (topic != Topic::News && topic != Topic::Reaction)) continue;
        CAPTURE(book.texts[book.firstText[r]]);
        CHECK(std::any_of(criteria.begin(), criteria.end(), [](const Criterion& c) { return c.fact == Fact::Firsthand && c.lo == 1; }));
    }
    // Nobody answers a reaction: it asks nothing.
    for (std::uint32_t r = 0; r < book.rules.size(); ++r)
        for (std::uint32_t t = book.firstText[r]; t < book.firstText[r + 1]; ++t) {
            CAPTURE(book.texts[t]);
            CHECK_FALSE((static_cast<Topic>(book.rules.criteria(r).front().lo) == Topic::Reaction && book.texts[t].ends_with('?')));
        }
}

TEST_CASE("talk book: reads topics, facts, ranges and names") {
    const TalkBook book = parseTalkBook(withRest("# a comment\r\n\nnews kind=fight-theft hour=18-23 firsthand=yes +cold : Look : there!\r\n  : And here.\r\n"));
    REQUIRE(book.rules.size() == 11);
    CHECK(book.firstText[1] == 2);
    CHECK(book.texts[1] == "And here.");
    CHECK(book.tones[0] == Tone::Cold);
    CHECK(book.tones[1] == Tone::Plain);
    CHECK(book.texts[0] == "Look : there!");
    const auto c = book.rules.criteria(0);
    REQUIRE(c.size() == 4);
    CHECK((c[0].fact == Fact::Topic && c[0].lo == 1 && c[0].hi == 1));
    CHECK((c[1].fact == Fact::EventKind && c[1].lo == 1 && c[1].hi == 2));
    CHECK((c[2].fact == Fact::Hour && c[2].lo == 18 && c[2].hi == 23));
    CHECK((c[3].fact == Fact::Firsthand && c[3].lo == 1 && c[3].hi == 1));
}

TEST_CASE("talk book: refuses what could be wrong") {
    for (const char* rule : {"gossip : Hm.", "news color=1 : Hm.", "news hour=24 : Hm.", "news hour=9-8 : Hm.", "news kind=party : Hm.", "news hour : Hm.",
                             "news hour=1 hour=2 : Hm.", "news : ", "news Hm.", "news : {what}", "news +loud : Hm.", "news kind=fight-theft : Over {thing}.", "news : {where", "greeting : {where}",
                             "news : {who} lost a ring.",                                // maybe the speaker
                             "reaction involved=no : Poor {who}!",                       // maybe the listener
                             "news involved=no : {who} and {other} had a fight.",        // maybe a theft
                             "news involved=yes : {partner} hit me.", "news kind=fight : {partner} hit me.",
                             "answer : {source} told me."}) {                            // maybe seen
        CAPTURE(rule);
        CHECK_THROWS_AS(parseTalkBook(withRest(std::string(rule) + "\n")), std::invalid_argument);
    }
    CHECK_THROWS_AS(parseTalkBook("greeting : Hello.\n"), std::invalid_argument); // the other topics are missing
}

TEST_CASE("talk book: fills the slots") {
    const Event fight{EventKind::Fight, Role::Tavern, 1, 100 * kTicksPerMinute, 1, 2, {}};
    const Slots s{2, 3, 4, &fight, 130 * kTicksPerMinute};
    CHECK(fillSlots("{who}, {other}: {partner} {where} {when}, {source}, {thing}; {speaker} {listener}.", s) ==
          nameOf(1) + ", " + nameOf(2) + ": " + nameOf(1) + " at the tavern a moment ago, " + nameOf(4) + ", a spilled drink; Agnes Albin.");
}

TEST_CASE("talk book: the first 10,000 names are all different") {
    std::vector<std::string> names;
    for (std::uint32_t id = 0; id < 10'000; ++id) names.push_back(nameOf(id));
    std::sort(names.begin(), names.end());
    CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}

TEST_CASE("talk relations: when there is no room, the one who matters least is forgotten") {
    Relations relations(2);
    for (std::uint32_t who = 0; who < kAcquaintances; ++who) relations.meet(1, 10 + who, who == 3 ? 0 : who == 5 ? -80 : 20).lastTalk = 100 + who;
    CHECK(relations.of(0).empty());
    relations.meet(1, 50, 5);
    CHECK(relations.find(1, 13) == nullptr); // neither liked nor disliked
    REQUIRE(relations.find(1, 50));
    relations.like(1, 50, 200);
    CHECK(relations.find(1, 50)->affinity == 100);
    relations.like(1, 50, -300);
    CHECK(relations.find(1, 50)->affinity == -100);
    relations.like(1, 99, 5); // a stranger: nothing
    relations.meet(1, 51, 0);
    CHECK(relations.find(1, 10) == nullptr); // liked as the others, but not seen for longest
    CHECK(relations.find(1, 15) != nullptr); // an enemy is not forgotten
    CHECK(relations.of(1).size() == kAcquaintances);
}

TEST_CASE("talk memory: when it is full, the least important goes, then the oldest") {
    std::vector<Event> events;
    for (std::uint32_t e = 0; e < 20; ++e) events.push_back({e == 0 ? EventKind::Birth : e == 5 ? EventKind::Lost : EventKind::Theft, Role::Home, 0, e});
    Memories memories(2);
    for (std::uint16_t e = 0; e < kMemories; ++e) CHECK(memories.learn(1, {e, 0, 0, 0, 1, e, kNone}, events));
    CHECK_FALSE(memories.learn(1, {3, 2, 0, 5, 0, 50, kNone}, events)); // known already: keeps the first source
    CHECK(memories.find(1, 3)->mouths == 0);
    CHECK(memories.find(1, 3)->detail == 0); // and what they believed
    CHECK(memories.learn(1, {16, 0, 0, 0, 1, 16, kNone}, events));
    CHECK(memories.find(1, 5) == nullptr); // the only lost ring
    CHECK(memories.learn(1, {17, 0, 0, 0, 1, 17, kNone}, events));
    CHECK(memories.find(1, 1) == nullptr); // the oldest theft
    CHECK(memories.find(1, 0) != nullptr); // older, but a birth
    events[18].kind = EventKind::Lost;
    CHECK_FALSE(memories.learn(1, {18, 0, 0, 0, 1, 18, kNone}, events)); // worth less than all the others
    CHECK(memories.of(1).size() == kMemories);
    CHECK(memories.of(0).empty());
    CHECK(memories.forgotten() == 3);
}

TEST_CASE("talk checker: finds each kind of false line") {
    RunOptions o;
    o.pathBudget = 3000;
    VillageSimulation village(smallVillage(4), o, MindKind::Utility);
    Seats seats(village);
    // Two people at a table, two at another one.
    std::vector<std::uint32_t> a, b;
    std::uint32_t tableA = kNone, tableB = kNone;
    while (tableB == kNone) {
        REQUIRE(village.tick() < 300 * kTicksPerMinute);
        village.step();
        seats.update();
        tableA = tableB = kNone;
        for (std::uint32_t object = 0; object < village.village().objects.size() && tableB == kNone; ++object) {
            std::uint32_t there[Seats::kMostPlaces];
            const std::uint32_t count = seats.sitting(object, there);
            if (count < 2) continue;
            (tableA == kNone ? tableA : tableB) = object;
            (tableB == kNone ? a : b).assign(there, there + count);
        }
    }
    // Outside the city: nobody sees it.
    const std::vector<Event> events = {{EventKind::Theft, Role::Workshop, 0, village.tick(), 0, kNone, {-100.0f, -100.0f}}};
    const auto faultsOf = [&](const std::vector<Line>& lines, const std::vector<Conversation>& conversations = {}) {
        TalkChecker checker(village);
        for (const Line& l : lines) checker.check(events, std::span(&l, 1), conversations);
        return checker.counts();
    };
    const auto line = [&](std::uint32_t speaker, std::uint32_t listener, std::uint32_t object, Topic topic, std::uint32_t source = kNone) {
        return Line{0, speaker, listener, object, topic, 0, 0, SmallSubject::Work, topic == Topic::Greeting ? kNone : 0u, source, false, false};
    };
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::Greeting)}).faults() == 0);
    CHECK(faultsOf({line(a[0], b[0], tableA, Topic::Greeting)}).misplaced == 1);
    CHECK(faultsOf({line(a[0], a[1], tableB, Topic::Greeting)}).misplaced == 1);
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0])}).unknown == 1);
    // Once told, even wrongly, the listener may tell it: only one false line. But they have it from that person, and saw nothing.
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0]), line(a[1], a[0], tableA, Topic::News, a[0])}).faults() == 1);
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0]), line(a[1], a[0], tableA, Topic::News, a[1])}).falseSource == 1);
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0]), line(a[1], a[0], tableA, Topic::News, b[0])}).falseSource == 1);
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0]), line(a[1], a[0], tableA, Topic::News)}).falseSource == 1);
    // A wrong detail has to be declared by the one who gets it wrong; those who repeat it are right to.
    const std::vector<Event> seen = {{EventKind::Theft, Role::Workshop, 2, village.tick(), 0, kNone, village.walkers().position(a[0])}};
    const auto detailFaults = [&](std::uint8_t first, bool slip, std::uint8_t second) {
        TalkChecker checker(village);
        Line lines[] = {line(a[0], a[1], tableA, Topic::News, a[0]), line(a[1], a[0], tableA, Topic::News, a[0])};
        lines[0].detail = first;
        lines[0].slip = slip;
        lines[1].detail = second;
        checker.check(seen, lines, {});
        return checker.counts();
    };
    CHECK(detailFaults(2, false, 2).faults() == 0);
    CHECK(detailFaults(3, false, 3).falseDetail == 1);
    CHECK(detailFaults(3, true, 3).faults() == 0);
    CHECK(detailFaults(3, true, 3).slips == 1);
    CHECK(detailFaults(2, false, 5).falseDetail == 1);
    Line knew = line(a[1], a[0], tableA, Topic::Reaction);
    knew.knew = true;
    CHECK(faultsOf({line(a[0], a[1], tableA, Topic::News, a[0]), knew}).falseKnew == 1);

    const auto conversation = [](std::uint32_t first, std::uint32_t second, std::uint32_t object) {
        Conversation c;
        c.first = first;
        c.second = second;
        c.object = object;
        return c;
    };
    const Line hello = line(a[0], a[1], tableA, Topic::Greeting);
    CHECK(faultsOf({hello}, {conversation(a[0], a[1], tableA), conversation(b[0], b[1], tableB), {}}).faults() == 0);
    CHECK(faultsOf({hello}, {conversation(a[0], a[0], tableA)}).badConversations == 1);
    CHECK(faultsOf({hello}, {conversation(a[0], b[1], tableA)}).badConversations == 1);
    CHECK(faultsOf({hello}, {conversation(a[0], a[1], tableA), conversation(a[1], a[0], tableA)}).badConversations == 1);
}

TEST_CASE("talk day: nobody says what they cannot know, same bits on 1, 2 and 6 threads and with every picker") {
    constexpr std::uint32_t kMinutes = 15 * 60; // until 19:00: people talk after work
    // At the same time: they share nothing. Many events, since few people see them in such a small village.
    const auto start = [&](std::uint32_t threads, PickerKind picker) { return std::async(std::launch::async, runDay, threads, TalkOptions{picker, 300}, kMinutes); };
    std::future<Day> first = start(1, PickerKind::Scan), others[] = {start(2, PickerKind::Sorted), start(6, PickerKind::Bits)};
    const Day one = first.get();
    CHECK(one.counts.faults() == 0);
    CHECK(one.noRule == 0);
    CHECK(one.goodbyes > 300);
    CHECK(one.cut == 0);
    CHECK(one.longest == 8);
    // Enough of each for the checks to mean something.
    CHECK(one.counts.lines > 2000);
    CHECK(one.counts.aboutEvents > 500);
    CHECK(one.counts.questions > 4);
    for (std::future<Day>& running : others) {
        const Day other = running.get();
        CHECK(other.prints == one.prints);
        CHECK(other.villageState == one.villageState);
    }
}

TEST_CASE("talk day: with slips, every wrong detail comes from one of them, same bits on 1 and 6 threads") {
    constexpr std::uint32_t kMinutes = 15 * 60;
    const auto start = [&](std::uint32_t threads, PickerKind picker) { return std::async(std::launch::async, runDay, threads, TalkOptions{picker, 300, 100}, kMinutes); };
    std::future<Day> running = start(6, PickerKind::Bits);
    const Day one = start(1, PickerKind::Scan).get(), six = running.get();
    CHECK(one.counts.faults() == 0);
    CHECK(one.counts.news > 300);
    const double share = static_cast<double>(one.counts.slips) / static_cast<double>(one.counts.news);
    CHECK(share > 0.05);
    CHECK(share < 0.15);
    CHECK(one.prints == six.prints);
}

TEST_CASE("talk day: who told you, back to a witness, as it was said") {
    RunOptions o;
    o.threads = 1;
    o.pathBudget = 3000;
    VillageSimulation village(smallVillage(4), o, MindKind::Utility);
    Talk talk(village, parseTalkBook(villageTalkText()), 4, {PickerKind::Bits, 300});
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> told; // event, from, to: ticks
    while (village.tick() < 15 * 60 * kTicksPerMinute) {
        village.step();
        talk.step();
        for (const Line& l : talk.lines())
            if (l.topic == Topic::News) told[{l.event, l.speaker, l.listener}].push_back(village.tick());
    }
    std::uint32_t whole = 0, longest = 0;
    for (std::uint32_t id = 0; id < village.agentCount(); ++id) {
        const std::vector<Memory> news = whatsNew(talk, id);
        CHECK(news.size() == talk.memories().of(id).size());
        for (const Memory& m : news) {
            const std::string said = tell(talk, id, m, village.tick());
            CAPTURE(said);
            CHECK_FALSE(said.empty());
            CHECK(said.find('{') == std::string::npos);
            const std::vector<ChainLink> chain = whoToldYou(talk, id, m.event);
            REQUIRE_FALSE(chain.empty());
            CHECK(chain.front().id == id);
            CHECK((chain.back().saw || !chain.back().remembers));
            whole += chain.back().saw;
            longest = std::max(longest, static_cast<std::uint32_t>(chain.size()));
            for (std::size_t k = 0; k + 1 < chain.size(); ++k) {
                const std::vector<std::uint32_t>& ticks = told[{m.event, chain[k + 1].id, chain[k].id}];
                CHECK(std::find(ticks.begin(), ticks.end(), chain[k].learned) != ticks.end());
            }
        }
    }
    CHECK(whole > 1000);
    CHECK(longest >= 3);
    CHECK(whoToldYou(talk, 0, static_cast<std::uint32_t>(talk.events().size())).empty());
}

TEST_CASE("talk day: the checker catches people who know everything, and talking changes nothing to their day") {
    constexpr std::uint32_t kMinutes = 9 * 60;
    RunOptions o;
    o.threads = 1;
    o.pathBudget = 3000;
    VillageSimulation silent(smallVillage(4), o, MindKind::Utility);
    std::future<Day> talking = std::async(std::launch::async, runDay, 1, TalkOptions{PickerKind::Scan, 300, 0, true}, kMinutes);
    while (silent.tick() < kMinutes * kTicksPerMinute) silent.step();
    const Day all = talking.get();
    CHECK(all.counts.unknown > 20);
    CHECK(all.counts.badConversations == 0);
    CHECK(silent.stateHash() == all.villageState);
}
