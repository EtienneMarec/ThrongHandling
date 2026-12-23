#include "bench/bench.h"
#include "bench/day_recorder.h"
#include "bench/talk_options.h"
#include "core/rng.h"
#include "sim/village/talk_checker.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <numeric>
#include <ostream>
#include <set>
#include <sstream>
#include <vector>

namespace throng {

namespace {

using namespace village;

constexpr std::uint32_t kHour = 60 * kTicksPerMinute;
constexpr std::size_t kTranscript = 30; // conversations

std::string whereIs(const VillageSimulation& v, std::uint32_t object) {
    constexpr const char* kWhere[] = {"in the square", "in a house", "at a workshop", "at the tavern"};
    return kWhere[static_cast<std::size_t>(v.village().buildings[v.village().objects[object].building].role)];
}

std::string clockAt(std::uint32_t tick) {
    const std::uint32_t minute = (kStartMinute + tick / kTicksPerMinute) % kMinutesPerDay;
    std::ostringstream s;
    s << minute / 60 << ':' << std::setw(2) << std::setfill('0') << minute % 60;
    return s.str();
}

Slots slotsOf(const Talk& talk, const Line& line, std::uint32_t tick) {
    return {line.speaker, line.listener, line.source, line.event == kNone ? nullptr : &talk.events()[line.event], tick,
            line.topic == Topic::News ? line.detail : std::uint8_t{0xFF}};
}

// A text someone heard or said.
struct Heard {
    std::uint32_t tick = 0, pattern = 0;
    bool said = false;
    std::string text;
};

std::string spoken(const Talk& talk, const Line& line, std::uint32_t tick) {
    if (line.rule == kNoRule) return "(no line)";
    return nameOf(line.speaker) + ": " + fillSlots(talk.book().texts[line.text], slotsOf(talk, line, tick));
}

// Every event, who saw it and every time it was told, for the video and the curves of tools/. One row each: what (event, saw, told), the
// event, the tick, two people (who and other; the witness; speaker and listener), then the kind and the place
// of the event; the detail, of the event or as told; for someone told, the mouths before them and the words.
class TalkLog {
public:
    bool open(const std::string& path) {
        const auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        file_.open(path, std::ios::binary);
        file_ << "what,event,tick,a,b,kind,x_m,y_m,detail,mouths,text\n";
        return static_cast<bool>(file_);
    }
    void add(const Talk& talk, std::uint32_t tick) {
        const auto person = [](std::uint32_t id) { return id == kNone ? std::string() : std::to_string(id); };
        for (; events_ < talk.events().size(); ++events_) {
            const Event& e = talk.events()[events_];
            file_ << "event," << events_ << ',' << tick << ',' << e.who << ',' << person(e.other) << ',' << static_cast<int>(e.kind) << ',' << e.position.x << ','
                  << e.position.y << ',' << static_cast<int>(e.detail) << ",,\n";
            for (std::uint32_t id = 0; id < talk.people(); ++id)
                if (const Memory* m = talk.memories().find(id, events_); m && m->source == id) file_ << "saw," << events_ << ',' << tick << ',' << id << ",,,,,,,\n";
        }
        for (const Line& l : talk.lines())
            if (l.topic == Topic::News && l.rule != kNoRule)
                file_ << "told," << l.event << ',' << tick << ',' << l.speaker << ',' << l.listener << ",,,," << static_cast<int>(l.detail) << ','
                       << static_cast<int>(l.mouths) << ",\"" << fillSlots(talk.book().texts[l.text], slotsOf(talk, l, tick))
                      << "\"\n";
    }

private:
    std::ofstream file_;
    std::uint32_t events_ = 0;
};

// Gives a false memory to someone who is talking and still has something to say: the last event, that they cannot know. kNone if there is
// nobody.
std::uint32_t plantFalseMemory(Talk& talk, const TalkChecker& checker, std::uint32_t& event) {
    for (event = static_cast<std::uint32_t>(talk.events().size()); event-- > 0;)
        for (const Conversation& c : talk.conversations())
            if (c.first != kNone && c.said <= 2 && c.length >= 6 && !checker.mayKnow(event, c.first) && !talk.events()[event].involves(c.second) &&
                talk.memories().of(c.first).empty() && talk.plant(c.first, event))
                return c.first;
    return kNone;
}

// The first one in a conversation who still has something to tell first, and what they will tell.
std::uint32_t twistMemory(Talk& talk, std::uint32_t& event) {
    for (const Conversation& c : talk.conversations())
        if (c.first != kNone && c.said <= 2 && talk.memories().of(c.first).size() == 1) {
            event = talk.memories().of(c.first).front().event;
            if (talk.memories().of(c.first).front().told == 0 && !talk.events()[event].involves(c.second) && talk.twist(c.first, event)) return c.first;
        }
    return kNone;
}

} // namespace

int runTalkReport(const Options& o, std::ostream& out, std::ostream& err) {
    const auto sim = makeSimulation(o.impl, o.scenario, o.run);
    auto* day = dynamic_cast<VillageSimulation*>(sim.get());
    if (!day) {
        err << "--talk-report needs a village version that decides, and a city with at least 3 buildings\n";
        return 2;
    }
    const std::uint32_t n = day->agentCount();
    Talk talk(*day, parseTalkBook(villageTalkText()), o.scenario.seed, talkOptions(o));
    TalkChecker checker(*day);

    DayRecorder recorder;
    TalkLog log;
    if ((!o.framesBin.empty() && !recorder.open(o.framesBin, *day)) || (!o.talkLog.empty() && !log.open(o.talkLog))) {
        err << "cannot write " << o.framesBin << " or " << o.talkLog << '\n';
        return 2;
    }

    std::vector<std::uint8_t> talked(n, 0);
    std::vector<std::uint32_t> uses(talk.book().texts.size(), 0);
    std::array<std::uint64_t, kEventKinds> toldKinds{};
    std::uint64_t repeated = 0, repeatedEither = 0, repeatedTemplate = 0, vague = 0;
    std::vector<std::vector<Heard>> heard(n); // by person: in the last hour
    std::uint64_t lines = 0, about = 0, mostLines = 0, unanswered = 0;
    std::uint32_t planted = kNone, plantedEvent = kNone;
    std::uint64_t plantedFaults = 0;
    std::map<std::uint32_t, std::string> sample; // by number of conversation: about one in 500
    std::set<std::uint32_t> finished;            // those with a goodbye
    while (day->tick() < (2 + 24 * o.talkDays) * kHour) {
        if (day->tick() == 2 * kHour) day->startCount(); // as in --village-report, so that both end in the same state
        if (!o.framesBin.empty() && day->tick() >= 2 * kHour && (day->tick() - 2 * kHour) % o.positionsEvery == 0) recorder.add(*day);
        day->step();
        talk.step();
        if (!o.talkLog.empty()) log.add(talk, day->tick());
        const std::uint64_t before = checker.counts().faults();
        checker.check(talk.events(), talk.lines(), talk.conversations());
        if (planted != kNone && checker.counts().faults() > before)
            for (const Line& l : talk.lines())
                if (l.speaker == planted && l.event == plantedEvent) plantedFaults += checker.counts().faults() - before;
        const std::uint32_t now = day->tick();
        for (const Line& l : talk.lines()) {
            unanswered += l.rule == kNoRule;
            if (rng::bits(o.scenario.seed, l.conversation, 0, 0) % 500 == 0 && !o.transcript.empty()) {
                std::string& text = sample[l.conversation];
                if (text.empty()) {
                    const auto who = [&](std::uint32_t id) { return nameOf(id) + " (" + std::string(jobName(talk.jobOf(id))) + ")"; };
                    const Acquaintance* known = talk.relations().find(l.speaker, l.listener);
                    text = "Conversation " + std::to_string(l.conversation) + ", " + clockAt(now) + ", " + whereIs(*day, l.object) + ": " + who(l.speaker) + " and " +
                           who(l.listener) + (!known || known->talks == 0 ? ", who had never talked" : "") + '\n';
                }
                text += "  " + spoken(talk, l, now) + '\n';
                if (l.topic == Topic::Goodbye) finished.insert(l.conversation);
            }
            const std::string text = l.rule == kNoRule ? "" : fillSlots(talk.book().texts[l.text], slotsOf(talk, l, now));
            std::vector<Heard>& past = heard[l.listener];
            std::erase_if(past, [&](const Heard& h) { return h.tick + kHour < now; });
            const auto before60 = [&](auto&& same) { return std::any_of(past.begin(), past.end(), same); };
            const bool again = before60([&](const Heard& h) { return !h.said && h.text == text; });
            const bool either = before60([&](const Heard& h) { return h.text == text; });
            const bool pattern = before60([&](const Heard& h) { return !h.said && h.pattern == l.text; });
            past.push_back({now, l.text, false, text});
            heard[l.speaker].push_back({now, l.text, true, text});
            if (now < 2 * kHour) continue;
            repeated += again;
            repeatedEither += either;
            repeatedTemplate += pattern;
            vague += l.rule != kNoRule && talk.book().rules.criteria(l.rule).size() == 1;
            ++lines;
            about += l.event != kNone;
            if (l.topic == Topic::News) ++toldKinds[static_cast<std::size_t>(talk.events()[l.event].kind)];
            talked[l.speaker] = talked[l.listener] = 1;
            if (l.rule != kNoRule) ++uses[l.text];
        }
        if (now >= 2 * kHour) mostLines = std::max<std::uint64_t>(mostLines, talk.lines().size());
        if (o.talkControl == "plant" && planted == kNone && now >= 14 * kHour) planted = plantFalseMemory(talk, checker, plantedEvent);
        if (o.talkControl == "twist" && planted == kNone && now >= 14 * kHour) planted = twistMemory(talk, plantedEvent);
    }
    day->endCount();

    if (!o.transcript.empty()) {
        const auto parent = std::filesystem::path(o.transcript).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        std::ofstream f(o.transcript, std::ios::binary);
        // kTranscript of them, drawn at random, in the order of the day.
        std::vector<std::uint32_t> drawn;
        for (const auto& entry : sample) drawn.push_back(entry.first);
        std::sort(drawn.begin(), drawn.end(), [&](std::uint32_t a, std::uint32_t b) { return rng::bits(o.scenario.seed, a, 1, 0) < rng::bits(o.scenario.seed, b, 1, 0); });
        drawn.resize(std::min(drawn.size(), kTranscript));
        std::sort(drawn.begin(), drawn.end());
        for (const std::uint32_t number : drawn) f << sample[number] << (finished.contains(number) ? "" : "  (one of them leaves)\n") << '\n';
        if (!f) {
            err << "cannot write " << o.transcript << '\n';
            return 2;
        }
    }
    std::vector<double> saw, knew;
    for (std::uint32_t e = 0; e < talk.events().size(); ++e) {
        saw.push_back(checker.saw(e));
        knew.push_back(checker.mayKnow(e) / static_cast<double>(n));
    }
    std::sort(saw.begin(), saw.end());
    std::sort(knew.begin(), knew.end());
    const auto middle = [](const std::vector<double>& v) { return v.empty() ? 0.0 : v[(v.size() - 1) / 2]; };
    double remembered = 0;
    for (std::uint32_t id = 0; id < n; ++id) remembered += static_cast<double>(talk.memories().of(id).size()) / n;
    for (const TalkChecker::Fault& f : checker.firstFaults())
        out << "fault at " << clockAt(f.tick) << ": " << f.what << " | " << spoken(talk, f.line, f.tick) << '\n';

    // Per person, at the end.
    double acquainted = 0, friends = 0, enemies = 0;
    for (std::uint32_t id = 0; id < n; ++id)
        for (const Acquaintance& a : talk.relations().of(id)) {
            acquainted += 1.0 / n;
            friends += a.affinity >= 25 ? 1.0 / n : 0.0;
            enemies += a.affinity < kEnemies ? 1.0 / n : 0.0;
        }
    const auto share = [&](std::uint64_t count) { return static_cast<double>(count) / static_cast<double>(std::max<std::uint64_t>(1, lines)); };

    // For whoever writes the lines: those that come back most.
    std::vector<std::uint32_t> most(uses.size());
    std::iota(most.begin(), most.end(), 0u);
    std::sort(most.begin(), most.end(), [&](std::uint32_t a, std::uint32_t b) { return uses[a] != uses[b] ? uses[a] > uses[b] : a < b; });
    for (std::size_t k = 0; k < std::min<std::size_t>(20, most.size()); ++k)
        out << "said " << uses[most[k]] << " times: " << talk.book().texts[most[k]] << '\n';
    out << "events told, by kind (fight, theft, quarrel, lost, birth, accident, song):";
    for (std::uint32_t k = 1; k < kEventKinds; ++k) out << ' ' << toldKinds[k];
    out << '\n';

    const TalkChecker::Counts& c = checker.counts();
    std::ostringstream row;
    row << o.impl << ',' << n << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.talkPicker << ',' << o.talkControl << ',' << talk.events().size()
        << ',' << talk.started() << ',' << c.lines << ',' << c.aboutEvents << ',' << c.questions << ',' << c.unknown << ',' << c.falseSource << ',' << c.falseKnew << ','
        << c.falseDetail << ',' << c.news << ',' << c.slips << ',' << c.misplaced << ','
        << c.badConversations << ',' << unanswered << ',' << (planted == kNone ? 0 : 1) << ',' << plantedFaults << ',' << static_cast<double>(lines) / n << ','
        << static_cast<double>(std::count(talked.begin(), talked.end(), std::uint8_t{1})) / n << ','
        << static_cast<double>(about) / static_cast<double>(std::max<std::uint64_t>(1, lines)) << ',' << mostLines << ','
        << middle(saw) << ',' << middle(knew) << ',' << (knew.empty() ? 0.0 : knew.back()) << ',' << remembered << ',' << talk.memories().forgotten() << ','
        << talk.memories().forgottenUntold() << ',' << share(repeated) << ',' << share(repeatedEither) << ',' << share(repeatedTemplate) << ',' << share(vague) << ','
        << uses.size() << ',' << std::count(uses.begin(), uses.end(), 0u) << ',' << share(uses[most.front()]) << ',' << acquainted << ',' << friends << ',' << enemies << ',' << std::hex << std::setfill('0') << std::setw(16) << day->stateHash() << ',' << std::setw(16) << talk.stateHash();
    const std::string header = "impl,agents,seed,threads,picker,control,events,conversations,lines,about_events,answers,unknown,false_source,false_knew,false_detail,news,slips,misplaced,"
                               "bad_conversations,no_rule,planted,planted_faults,lines_per_person,talked_share,about_event_share,most_lines_per_tick,"
                               "witnesses_p50,may_know_p50,may_know_max,memories_mean,forgotten,forgotten_untold,repeated,repeated_or_said,repeated_pattern,vague,texts,texts_unused,most_said,"
                               "acquaintances,friends,enemies,village_state,talk_state";
    out << header << '\n' << row.str() << '\n';
    if (o.summaryCsv.empty()) return 0;
    const auto parent = std::filesystem::path(o.summaryCsv).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !std::filesystem::exists(o.summaryCsv);
    std::ofstream f(o.summaryCsv, std::ios::app);
    if (fresh) f << header << '\n';
    f << row.str() << '\n';
    if (!f) {
        err << "cannot write " << o.summaryCsv << '\n';
        return 2;
    }
    return 0;
}

} // namespace throng
