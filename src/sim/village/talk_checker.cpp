#include "sim/village/talk_checker.h"

#include "sim/nav/follow_path.h"

#include <algorithm>
#include <cmath>

namespace throng::village {

void TalkChecker::addEvent(const Event& event) {
    const std::uint32_t n = village_.agentCount();
    Known k{std::vector<std::uint32_t>(n, kNone), std::vector<std::uint8_t>(n, 0), std::vector<std::uint8_t>(n, 0), {}};
    for (std::uint32_t id = 0; id < n; ++id) {
        const Vec2 p = village_.walkers().position(id);
        const double dx = double{p.x} - double{event.position.x}, dy = double{p.y} - double{event.position.y};
        const bool inBed = village_.reservations().holding(id).inUse() && village_.action(id) == Action::Sleep;
        if (std::hypot(dx, dy) > 10.001 || inBed || !nav::clearLine(village_.village().grid, p, event.position)) continue;
        k.since[id] = village_.tick();
        k.witness[id] = 1;
        k.details[id] = static_cast<std::uint8_t>(1u << event.detail);
    }
    known_.push_back(std::move(k));
}

bool TalkChecker::together(std::uint32_t a, std::uint32_t b, std::uint32_t object) const {
    const auto uses = [&](std::uint32_t id) {
        const Holding& h = village_.reservations().holding(id);
        return h.inUse() && h.object == object && village_.action(id) == Action::Meet && !village_.walkers().onGround(id);
    };
    return a != b && a < village_.agentCount() && b < village_.agentCount() && uses(a) && uses(b);
}

void TalkChecker::fault(std::uint64_t& count, const Line& line, const char* what) {
    ++count;
    if (faults_.size() < kKept) faults_.push_back({village_.tick(), line, what});
}

void TalkChecker::check(std::span<const Event> events, std::span<const Line> lines, std::span<const Conversation> conversations) {
    while (known_.size() < events.size()) addEvent(events[known_.size()]);
    const std::uint32_t now = village_.tick();

    std::fill(talking_.begin(), talking_.end(), std::uint8_t{0});
    for (const Conversation& c : conversations) {
        if (c.first == kNone) continue;
        const bool good = together(c.first, c.second, c.object) && !talking_[c.first] && !talking_[c.second];
        if (!good) {
            Line line;
            line.conversation = c.number;
            line.speaker = c.first;
            line.listener = c.second;
            line.object = c.object;
            fault(counts_.badConversations, line, "a conversation between people who are not both there and free");
            continue;
        }
        talking_[c.first] = talking_[c.second] = 1;
    }

    // Two conversations never share anybody, so the order of the lines of a tick does not matter.
    for (const Line& line : lines) {
        ++counts_.lines;
        if (!together(line.speaker, line.listener, line.object)) {
            fault(counts_.misplaced, line, "the two are not at the same place");
            continue;
        }
        if (line.event == kNone) {
            if (aboutEvent(line.topic)) fault(counts_.misplaced, line, "about an event, but which one?");
            continue;
        }
        ++counts_.aboutEvents;
        counts_.questions += line.topic == Topic::Answer;
        Known& k = known_.at(line.event);
        if (k.since[line.speaker] == kNone) {
            fault(counts_.unknown, line, "the speaker cannot know this event");
        } else if (line.source != kNone) {
            const std::vector<std::uint32_t>& by = k.toldBy[line.speaker];
            const bool right = line.source == line.speaker ? k.witness[line.speaker] != 0
                                                           : std::find(by.begin(), by.end(), line.source) != by.end();
            if (!right) fault(counts_.falseSource, line, "the speaker does not have it from there");
        } else if (line.topic == Topic::News || line.topic == Topic::Answer) {
            fault(counts_.falseSource, line, "no source");
        }
        if (line.topic == Topic::Reaction && (line.knew || line.saw)) {
            // They were told a minute ago: they knew only if it was before, or if they saw it happen at that very moment.
            const std::uint32_t told = now - kTicksPerMinute, since = k.since[line.speaker];
            if (since > told || (since == told && !k.witness[line.speaker])) fault(counts_.falseKnew, line, "the speaker did not know before");
            else if (line.saw && !k.witness[line.speaker]) fault(counts_.falseKnew, line, "the speaker was not there");
        }
        if (line.topic == Topic::News) {
            ++counts_.news;
            counts_.slips += line.slip;
            if (k.since[line.speaker] != kNone && !line.slip && !(k.details[line.speaker] >> line.detail & 1))
                fault(counts_.falseDetail, line, "nobody told the speaker this detail");
            k.details[line.listener] = static_cast<std::uint8_t>(k.details[line.listener] | 1u << line.detail);
            if (k.since[line.listener] == kNone) k.since[line.listener] = now;
            std::vector<std::uint32_t>& by = k.toldBy[line.listener];
            if (std::find(by.begin(), by.end(), line.speaker) == by.end()) by.push_back(line.speaker);
        }
    }
}

std::uint32_t TalkChecker::mayKnow(std::uint32_t event) const {
    const Known& k = known_.at(event);
    return static_cast<std::uint32_t>(k.since.size() - static_cast<std::size_t>(std::count(k.since.begin(), k.since.end(), kNone)));
}

std::uint32_t TalkChecker::saw(std::uint32_t event) const {
    const Known& k = known_.at(event);
    return static_cast<std::uint32_t>(std::count(k.witness.begin(), k.witness.end(), std::uint8_t{1}));
}

} // namespace throng::village
