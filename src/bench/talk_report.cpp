#include "bench/bench.h"
#include "core/rng.h"
#include "sim/village/talk_checker.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <ostream>
#include <sstream>
#include <vector>

namespace throng {

namespace {

using namespace village;

constexpr std::uint32_t kHour = 60 * kTicksPerMinute;

std::string clockAt(std::uint32_t tick) {
    const std::uint32_t minute = (kStartMinute + tick / kTicksPerMinute) % kMinutesPerDay;
    std::ostringstream s;
    s << minute / 60 << ':' << std::setw(2) << std::setfill('0') << minute % 60;
    return s.str();
}

std::string spoken(const Talk& talk, const Line& line, std::uint32_t tick) {
    if (line.rule == kNoRule) return "(no line)";
    return nameOf(line.speaker) + ": " + fillSlots(talk.book().texts[line.rule], {line.speaker, line.listener, line.source,
                                                                                  line.event == kNone ? nullptr : &talk.events()[line.event], tick});
}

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

} // namespace

int runTalkReport(const Options& o, std::ostream& out, std::ostream& err) {
    const auto sim = makeSimulation(o.impl, o.scenario, o.run);
    auto* day = dynamic_cast<VillageSimulation*>(sim.get());
    if (!day) {
        err << "--talk-report needs a village version that decides, and a city with at least 3 buildings\n";
        return 2;
    }
    const std::uint32_t n = day->agentCount();
    TalkOptions options;
    options.picker = o.talkPicker == "bits" ? PickerKind::Bits : o.talkPicker == "sorted" ? PickerKind::Sorted : PickerKind::Scan;
    options.eventsPerDay = o.talkEvents;
    options.omniscient = o.talkControl == "omniscient";
    Talk talk(*day, parseTalkBook(villageTalkText()), o.scenario.seed, options);
    TalkChecker checker(*day);

    std::vector<std::uint8_t> talked(n, 0);
    std::vector<std::uint32_t> uses(talk.book().texts.size(), 0);
    std::uint64_t lines = 0, about = 0, mostLines = 0, unanswered = 0;
    std::uint32_t planted = kNone, plantedEvent = kNone;
    std::uint64_t plantedFaults = 0;
    std::map<std::uint32_t, std::string> sample; // by number of conversation
    while (day->tick() < 26 * kHour) {
        if (day->tick() == 2 * kHour) day->startCount(); // as in --village-report, so that both end in the same state
        day->step();
        talk.step();
        const std::uint64_t before = checker.counts().faults();
        checker.check(talk.events(), talk.lines(), talk.conversations());
        if (planted != kNone && checker.counts().faults() > before)
            for (const Line& l : talk.lines())
                if (l.speaker == planted && l.event == plantedEvent) plantedFaults += checker.counts().faults() - before;
        const std::uint32_t now = day->tick();
        for (const Line& l : talk.lines()) {
            unanswered += l.rule == kNoRule;
            if (rng::bits(o.scenario.seed, l.conversation, 0, 0) % 2000 == 0 && !o.transcript.empty()) {
                std::string& text = sample[l.conversation];
                if (text.empty()) text = "Conversation " + std::to_string(l.conversation) + ", " + clockAt(now) + '\n';
                text += "  " + spoken(talk, l, now) + '\n';
            }
            if (now < 2 * kHour) continue;
            ++lines;
            about += l.event != kNone;
            talked[l.speaker] = talked[l.listener] = 1;
            if (l.rule != kNoRule) ++uses[l.rule];
        }
        if (now >= 2 * kHour) mostLines = std::max<std::uint64_t>(mostLines, talk.lines().size());
        if (o.talkControl == "plant" && planted == kNone && now >= 14 * kHour) planted = plantFalseMemory(talk, checker, plantedEvent);
    }
    day->endCount();

    if (!o.transcript.empty()) {
        const auto parent = std::filesystem::path(o.transcript).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        std::ofstream f(o.transcript, std::ios::binary);
        for (const auto& [number, text] : sample) f << text << '\n';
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

    const TalkChecker::Counts& c = checker.counts();
    std::ostringstream row;
    row << o.impl << ',' << n << ',' << o.scenario.seed << ',' << o.run.threads << ',' << o.talkPicker << ',' << o.talkControl << ',' << talk.events().size()
        << ',' << talk.started() << ',' << c.lines << ',' << c.aboutEvents << ',' << c.questions << ',' << c.unknown << ',' << c.falseSource << ',' << c.falseKnew << ',' << c.misplaced << ','
        << c.badConversations << ',' << unanswered << ',' << (planted == kNone ? 0 : 1) << ',' << plantedFaults << ',' << static_cast<double>(lines) / n << ','
        << static_cast<double>(std::count(talked.begin(), talked.end(), std::uint8_t{1})) / n << ','
        << static_cast<double>(about) / static_cast<double>(std::max<std::uint64_t>(1, lines)) << ',' << mostLines << ','
        << middle(saw) << ',' << middle(knew) << ',' << (knew.empty() ? 0.0 : knew.back()) << ',' << remembered << ',' << talk.memories().forgotten() << ','
        << std::count(uses.begin(), uses.end(), 0u) << ',' << std::hex << std::setfill('0') << std::setw(16) << day->stateHash() << ',' << std::setw(16) << talk.stateHash();
    const std::string header = "impl,agents,seed,threads,picker,control,events,conversations,lines,about_events,answers,unknown,false_source,false_knew,misplaced,"
                               "bad_conversations,no_rule,planted,planted_faults,lines_per_person,talked_share,about_event_share,most_lines_per_tick,"
                               "witnesses_p50,may_know_p50,may_know_max,memories_mean,forgotten,rules_unused,village_state,talk_state";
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
