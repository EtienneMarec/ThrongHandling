#include "sim/village/talk_book.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <initializer_list>
#include <optional>
#include <stdexcept>

namespace throng::village {

namespace {

constexpr std::array<std::string_view, kTopics> kTopicNames = {"greeting", "news", "reaction", "whotoldyou", "answer", "asknews", "smalltalk", "goodbye"};
constexpr std::array<std::string_view, kEventKinds> kKindNames = {"none", "fight", "theft", "quarrel", "lost", "birth"};
constexpr std::array<std::string_view, 4> kPlaceNames = {"square", "home", "workshop", "tavern"}; // as in Role
constexpr std::array<std::string_view, 2> kNoYes = {"no", "yes"};

// In the order of Fact, the topic excepted: it is the first word. The values are numbers from 0, or the names given here.
struct FactName {
    std::string_view name;
    std::span<const std::string_view> values = {};
};
const std::array<FactName, kFacts> kFactNames = {{
    {"topic", kTopicNames},
    {"kind", kKindNames}, {"firsthand", kNoYes}, {"mouths"}, {"age"}, {"event_place", kPlaceNames}, {"knew", kNoYes}, {"involved", kNoYes},
    {"listener_involved", kNoYes},
    {"affinity"}, {"times_met"}, {"last_talk"}, {"job"}, {"listener_job"}, {"same_work", kNoYes}, {"same_home", kNoYes}, {"temper"}, {"listener_temper"},
    {"hunger"}, {"sleep"}, {"social"}, {"clean"},
    {"spot", kPlaceNames}, {"hour"}, {"table", kNoYes}, {"crowd"}, {"line"}, {"after", kTopicNames}, {"tone"}, {"mood"}, {"listener_mood"},
}};

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::optional<std::uint8_t> valueOf(const FactName& fact, std::string_view word) {
    const auto named = std::find(fact.values.begin(), fact.values.end(), word);
    if (named != fact.values.end()) return static_cast<std::uint8_t>(named - fact.values.begin());
    std::uint8_t v = 0;
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), v);
    if (!fact.values.empty() || error != std::errc{} || end != word.data() + word.size()) return std::nullopt;
    return v;
}

// Calls f(slot) for every {slot}; false if a brace is not closed.
template <typename F>
bool forEachSlot(std::string_view text, F&& f) {
    for (std::size_t open = text.find('{'); open != text.npos; open = text.find('{', open + 1)) {
        const std::size_t close = text.find('}', open);
        if (close == text.npos) return false;
        f(text.substr(open + 1, close - open - 1));
    }
    return true;
}

// The reason why the text could be wrong with these criteria, empty if it cannot.
std::string slotProblem(std::span<const Criterion> criteria, std::string_view text) {
    const auto only = [&](Fact fact, std::initializer_list<std::uint8_t> values) { // the fact can have no other value than these
        const auto c = std::find_if(criteria.begin(), criteria.end(), [&](const Criterion& x) { return x.fact == fact; });
        if (c == criteria.end()) return false;
        for (std::uint32_t v = c->lo; v <= c->hi; ++v)
            if (std::find(values.begin(), values.end(), static_cast<std::uint8_t>(v)) == values.end()) return false;
        return true;
    };
    constexpr auto kind = [](EventKind k) { return static_cast<std::uint8_t>(k); };
    const auto topic = static_cast<Topic>(criteria.front().lo);
    std::string problem;
    const bool closed = forEachSlot(text, [&](std::string_view slot) {
        if (!problem.empty() || slot == "speaker" || slot == "listener") return;
        if (!aboutEvent(topic)) {
            problem = "this topic is about no event";
        } else if (slot == "where" || slot == "when") {
        } else if (slot == "who" || slot == "other") {
            // Nobody speaks of oneself by name, nor of the one they speak to.
            if (!only(Fact::SpeakerInvolved, {0})) problem = "a name needs involved=no";
            else if (topic != Topic::News && !only(Fact::ListenerInvolved, {0})) problem = "a name needs listener_involved=no";
            else if (slot == "other" && !only(Fact::EventKind, {kind(EventKind::Fight), kind(EventKind::Quarrel)})) problem = "{other} needs a fight or a quarrel";
        } else if (slot == "partner") {
            if (!only(Fact::SpeakerInvolved, {1})) problem = "{partner} needs involved=yes";
            else if (!only(Fact::EventKind, {kind(EventKind::Fight), kind(EventKind::Quarrel)})) problem = "{partner} needs a fight or a quarrel";
        } else if (slot == "source") {
            if (topic != Topic::News && topic != Topic::Answer) problem = "{source} is for news and answers";
            else if (!only(Fact::Firsthand, {0})) problem = "{source} needs firsthand=no";
        } else {
            problem = "unknown slot {" + std::string(slot) + "}";
        }
    });
    return closed ? problem : "a brace is not closed";
}

} // namespace

TalkBook parseTalkBook(std::string_view text) {
    TalkBook book;
    std::array<bool, kTopics> always{};
    std::vector<Criterion> criteria;
    std::uint32_t number = 0;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = trim(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        ++number;
        if (line.empty() || line.front() == '#') continue;
        const auto fail = [&](const std::string& what) { throw std::invalid_argument("talk rules, line " + std::to_string(number) + ": " + what); };

        const std::size_t colon = line.find(" : ");
        if (colon == line.npos) fail("no \" : \" before the text");
        std::string_view left = trim(line.substr(0, colon));
        criteria.clear();
        while (!left.empty()) {
            const std::size_t space = std::min(left.find(' '), left.size());
            const std::string_view word = left.substr(0, space);
            left = trim(left.substr(space));
            if (criteria.empty()) { // the topic
                const auto topic = valueOf(kFactNames[0], word);
                if (!topic) fail("unknown topic " + std::string(word));
                criteria.push_back({Fact::Topic, *topic, *topic});
                continue;
            }
            const std::size_t equal = std::min(word.find('='), word.size());
            const auto fact = std::find_if(kFactNames.begin() + 1, kFactNames.end(), [&](const FactName& f) { return f.name == word.substr(0, equal); });
            if (fact == kFactNames.end() || equal == word.size()) fail("unknown fact " + std::string(word));
            const std::string_view values = word.substr(equal + 1);
            const std::size_t dash = std::min(values.find('-'), values.size());
            const auto lo = valueOf(*fact, values.substr(0, dash));
            const auto hi = dash == values.size() ? lo : valueOf(*fact, values.substr(dash + 1));
            if (!lo || !hi) fail("not a value: " + std::string(word));
            criteria.push_back({static_cast<Fact>(fact - kFactNames.begin()), *lo, *hi});
        }
        if (criteria.empty()) fail("no topic");
        const std::string_view said = trim(line.substr(colon + 3));
        if (said.empty()) fail("no text");
        if (const std::string problem = slotProblem(criteria, said); !problem.empty()) fail(problem);
        try {
            book.rules.add(criteria);
        } catch (const std::invalid_argument& e) {
            fail(e.what());
        }
        book.texts.emplace_back(said);
        if (criteria.size() == 1) always[criteria.front().lo] = true;
    }
    for (std::uint32_t t = 0; t < kTopics; ++t)
        if (!always[t]) throw std::invalid_argument("talk rules: no rule without facts for the topic " + std::string(kTopicNames[t]));
    return book;
}

std::string nameOf(std::uint32_t id) {
    constexpr std::array<std::string_view, 16> kNames = {"Ada", "Bruno", "Clara", "Denis", "Elsa", "Felix", "Greta", "Hugo",
                                                         "Ida", "Jonas", "Karla", "Leo", "Mina", "Nils", "Olga", "Peter"};
    return std::string(kNames[id % kNames.size()]) + '-' + std::to_string(id);
}

std::string fillSlots(std::string_view text, const Slots& s) {
    std::string out;
    while (!text.empty()) {
        const std::size_t open = std::min(text.find('{'), text.size());
        out += text.substr(0, open);
        if (open == text.size()) break;
        const std::size_t close = text.find('}', open);
        const std::string_view slot = text.substr(open + 1, close - open - 1);
        text.remove_prefix(close + 1);
        if (slot == "speaker") out += nameOf(s.speaker);
        else if (slot == "listener") out += nameOf(s.listener);
        else if (slot == "source") out += nameOf(s.source);
        else if (slot == "who") out += nameOf(s.event->who);
        else if (slot == "other") out += nameOf(s.event->other);
        else if (slot == "partner") out += nameOf(s.event->who == s.speaker ? s.event->other : s.event->who);
        else if (slot == "where") {
            constexpr std::array<std::string_view, 4> kWhere = {"in the square", "in a house", "at a workshop", "at the tavern"};
            out += kWhere[static_cast<std::size_t>(s.event->place)];
        } else if (slot == "when") {
            const std::uint32_t minutes = (s.tick - s.event->tick) / kTicksPerMinute;
            const auto day = [](std::uint32_t tick) { return (kStartMinute + tick / kTicksPerMinute) / kMinutesPerDay; };
            out += minutes < 10 ? "just now" : minutes < 60 ? "a moment ago" : minutes < 240 ? "a few hours ago"
                   : day(s.tick) == day(s.event->tick) ? "earlier today" : day(s.tick) == day(s.event->tick) + 1 ? "yesterday" : "the other day";
        }
    }
    return out;
}

} // namespace throng::village
