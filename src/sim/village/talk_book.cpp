#include "sim/village/talk_book.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <initializer_list>
#include <optional>
#include <stdexcept>

namespace throng::village {

namespace {

constexpr std::array<std::string_view, kTopics> kTopicNames = {"greeting", "news", "reaction", "whotoldyou", "answer", "asknews", "nonews",
                                                                "smalltalk", "reply", "goodbye"};
constexpr std::array<std::string_view, kEventKinds> kKindNames = {"none", "fight", "theft", "quarrel", "lost", "birth", "accident", "song"};
constexpr std::array<std::string_view, 4> kPlaceNames = {"square", "home", "workshop", "tavern"}; // as in Role
constexpr std::array<std::string_view, 2> kNoYes = {"no", "yes"};
constexpr std::array<std::string_view, 5> kLikingNames = {"hostile", "cold", "neutral", "friend", "close"};
constexpr std::array<std::string_view, 4> kTimesNames = {"never", "once", "few", "often"};
constexpr std::array<std::string_view, 4> kLastNames = {"never", "today", "yesterday", "before"};
constexpr std::array<std::string_view, kJobs> kJobNames = {"smith", "baker", "weaver", "carpenter", "potter", "tanner", "brewer", "mason"};
constexpr std::array<std::string_view, 8> kTemperNames = {"plain", "grumpy", "cheerful", "shy", "gossip", "joker", "worrier", "proud"};
constexpr std::array<std::string_view, 4> kToneNames = {"plain", "warm", "cold", "sad"};
constexpr std::array<std::string_view, 4> kMoodNames = {"fine", "cheerful", "upset", "tired"};
constexpr std::array<std::string_view, 8> kSubjectNames = {"work", "food", "rest", "home", "here", "you", "time", "washing"};

// {thing}, by kind of event and detail.
constexpr std::string_view kThings[kEventKinds][kDetails] = {
    {},
    {"a game of dice", "a spilled drink", "an old debt", "a bad joke", "a stool", "a wager", "an insult", "nothing at all"},
    {"a hammer", "a purse", "a good knife", "a coil of rope", "a cloak", "a pair of gloves", "a copper pot", "a week of pay"},
    {"money", "the last chair", "a borrowed tool", "the rent", "a broken promise", "the washing", "a rumor", "whose turn it was"},
    {"a ring", "a key", "a glove", "a hat", "a small knife", "a purse", "a brooch", "a letter"},
    {"girl", "boy", "girl", "boy", "girl", "boy", "girl", "boy"},
    {"a thumb", "a finger", "a knee", "an elbow", "a foot", "a shoulder", "a wrist", "an ankle"},
    {"an old ballad", "a drinking song", "a love song", "a sailor song", "a harvest song", "a sad tune", "a marching song", "a lullaby"}};

// In the order of Fact, the topic excepted: it is the first word. The values are numbers from 0, or the names given here.
struct FactName {
    std::string_view name;
    std::span<const std::string_view> values = {};
};
const std::array<FactName, kFacts> kFactNames = {{
    {"topic", kTopicNames},
    {"kind", kKindNames}, {"firsthand", kNoYes}, {"mouths"}, {"age"}, {"event_place", kPlaceNames}, {"knew", kNoYes}, {"involved", kNoYes},
    {"listener_involved", kNoYes},
    {"affinity", kLikingNames}, {"times_met", kTimesNames}, {"last_talk", kLastNames}, {"job", kJobNames}, {"listener_job", kJobNames},
    {"same_work", kNoYes}, {"same_home", kNoYes}, {"temper", kTemperNames}, {"listener_temper", kTemperNames},
    {"hunger"}, {"sleep"}, {"social"}, {"clean"},
    {"spot", kPlaceNames}, {"hour"}, {"table", kNoYes}, {"crowd"}, {"line"}, {"after", kTopicNames}, {"tone", kToneNames}, {"mood", kMoodNames},
    {"listener_mood", kMoodNames}, {"subject", kSubjectNames},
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
        } else if (slot == "thing") {
            const auto c = std::find_if(criteria.begin(), criteria.end(), [](const Criterion& x) { return x.fact == Fact::EventKind; });
            if (c == criteria.end() || c->lo != c->hi) problem = "{thing} needs one kind of event";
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
    book.firstText.push_back(0);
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

        const auto addText = [&](std::string_view said) {
            if (said.empty()) fail("no text");
            if (const std::string problem = slotProblem(criteria, said); !problem.empty()) fail(problem);
            book.texts.emplace_back(said);
        };
        if (line.front() == ':') { // another text for the rule above
            if (book.rules.size() == 0) fail("no rule above");
            addText(trim(line.substr(1)));
            book.firstText.back() = static_cast<std::uint32_t>(book.texts.size());
            continue;
        }

        const std::size_t colon = line.find(" : ");
        if (colon == line.npos) fail("no \" : \" before the text");
        std::string_view left = trim(line.substr(0, colon));
        criteria.clear();
        Tone tone = Tone::Plain;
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
            if (word.front() == '+') {
                const auto named = valueOf({"tone", kToneNames}, word.substr(1));
                if (!named) fail("unknown tone " + std::string(word));
                tone = static_cast<Tone>(*named);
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
        try {
            book.rules.add(criteria);
        } catch (const std::invalid_argument& e) {
            fail(e.what());
        }
        addText(trim(line.substr(colon + 3)));
        book.tones.push_back(tone);
        book.firstText.push_back(static_cast<std::uint32_t>(book.texts.size()));
        if (criteria.size() == 1) always[criteria.front().lo] = true;
    }
    for (std::uint32_t t = 0; t < kTopics; ++t)
        if (!always[t]) throw std::invalid_argument("talk rules: no rule without facts for the topic " + std::string(kTopicNames[t]));
    return book;
}

namespace {

constexpr std::array<std::string_view, 100> kFirstNames = {
    "Ada", "Adrian", "Agnes", "Albin", "Alma", "Anselm", "Astrid", "August", "Barbara", "Basil", "Beata", "Benno", "Berta", "Bruno", "Cecily",
    "Clara", "Clement", "Cora", "Cyril", "Dagmar", "Daria", "Denis", "Dora", "Edgar", "Edith", "Egon", "Elias", "Elsa", "Emil", "Emma",
    "Erik", "Esther", "Eva", "Fabian", "Felix", "Fiona", "Flora", "Frida", "Gerda", "Gideon", "Greta", "Gustav", "Hanna", "Hector", "Hedda",
    "Helga", "Henry", "Hilda", "Hugo", "Ida", "Igor", "Ilse", "Ines", "Iris", "Isaac", "Ivo", "Jana", "Jasper", "Joel", "Jonas",
    "Judith", "Julia", "Karl", "Karla", "Klaus", "Lars", "Lena", "Leo", "Linda", "Lorenz", "Lucas", "Lydia", "Magda", "Magnus", "Marta",
    "Matthias", "Mina", "Moritz", "Nadia", "Nils", "Nora", "Odile", "Olga", "Oscar", "Otto", "Paula", "Peter", "Petra", "Quentin", "Rosa",
    "Rufus", "Sabina", "Silas", "Sonja", "Stefan", "Tessa", "Theo", "Ursula", "Viktor", "Wanda"};
constexpr std::array<std::string_view, 100> kSurnames = {
    "Acker", "Alder", "Ambler", "Arden", "Ashby", "Barrow", "Bauer", "Beck", "Birch", "Bishop", "Blackwood", "Brandt", "Brook", "Burke", "Byrne",
    "Carver", "Castell", "Chandler", "Cole", "Cooper", "Cray", "Dahl", "Dale", "Draper", "Drake", "Eckert", "Elm", "Falk", "Farrow", "Fenn",
    "Fischer", "Fletcher", "Ford", "Frost", "Gale", "Garrick", "Glover", "Graves", "Haas", "Hale", "Harrow", "Hart", "Hawk", "Heath", "Hill",
    "Holm", "Hooper", "Horn", "Hunter", "Jansen", "Keller", "Kemp", "Kettle", "Kirk", "Knox", "Lang", "Larch", "Lindt", "Locke", "Marsh",
    "Mercer", "Miller", "Moor", "Nash", "North", "Oakley", "Palmer", "Parson", "Pike", "Potts", "Quill", "Rane", "Reed", "Ridley", "Rook",
    "Rowan", "Sander", "Sawyer", "Selby", "Shaw", "Sorel", "Stark", "Stone", "Storm", "Tanner", "Thorne", "Tiller", "Turner", "Vance", "Voss",
    "Wade", "Walker", "Ward", "Weber", "Wells", "West", "Winter", "Wolf", "Wright", "York"};

} // namespace

std::string_view jobName(std::uint32_t job) { return kJobNames[job]; }
std::string firstNameOf(std::uint32_t id) { return std::string(kFirstNames[id % 100]); }
std::string nameOf(std::uint32_t id) { return firstNameOf(id) + ' ' + std::string(kSurnames[(id / 100 + id % 100 * 7) % 100]); }

std::string fillSlots(std::string_view text, const Slots& s) {
    std::string out;
    while (!text.empty()) {
        const std::size_t open = std::min(text.find('{'), text.size());
        out += text.substr(0, open);
        if (open == text.size()) break;
        const std::size_t close = text.find('}', open);
        const std::string_view slot = text.substr(open + 1, close - open - 1);
        text.remove_prefix(close + 1);
        const std::size_t added = out.size();
        const bool opens = added == 0 || out.ends_with(". ") || out.ends_with("! ") || out.ends_with("? "); // a sentence
        if (slot == "speaker") out += firstNameOf(s.speaker);
        else if (slot == "listener") out += firstNameOf(s.listener);
        else if (slot == "source") out += nameOf(s.source);
        else if (slot == "who") out += nameOf(s.event->who);
        else if (slot == "other") out += nameOf(s.event->other);
        else if (slot == "partner") out += nameOf(s.event->who == s.speaker ? s.event->other : s.event->who);
        else if (slot == "thing") out += kThings[static_cast<std::size_t>(s.event->kind)][s.detail == 0xFF ? s.event->detail : s.detail];
        else if (slot == "where") {
            constexpr std::array<std::string_view, 4> kWhere = {"in the square", "in a house", "at a workshop", "at the tavern"};
            out += kWhere[static_cast<std::size_t>(s.event->place)];
        } else if (slot == "when") {
            const std::uint32_t minutes = (s.tick - s.event->tick) / kTicksPerMinute;
            const auto day = [](std::uint32_t tick) { return (kStartMinute + tick / kTicksPerMinute) / kMinutesPerDay; };
            out += minutes < 10 ? "just now" : minutes < 60 ? "a moment ago" : minutes < 240 ? "a few hours ago"
                   : day(s.tick) == day(s.event->tick) ? "earlier today" : day(s.tick) == day(s.event->tick) + 1 ? "yesterday" : "the other day";
        }
        if (opens && added < out.size() && out[added] >= 'a' && out[added] <= 'z') out[added] = static_cast<char>(out[added] - 'a' + 'A');
    }
    return out;
}

} // namespace throng::village
