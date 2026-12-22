#include "sim/village/talk.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <utility>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kPartner = 43, kLength = 44, kTopicDraw = 45, kRuleDraw = 46, kTemper = 47;

constexpr std::uint32_t kShortest = 4, kLongest = 8; // lines
constexpr float kRestMinutes = 20.0f;   // after this long without talking, anybody wants to; lonely people sooner
constexpr std::uint32_t kLinesPerTask = 8;
constexpr std::uint32_t kStaleMinutes = 2 * kMinutesPerDay; // older news interests nobody
constexpr std::uint32_t kMostTold = 5;  // people tire of telling the same thing

std::uint8_t level(float need) { return static_cast<std::uint8_t>(std::min(3.0f, need * 4.0f)); } // 0 (urgent) to 3

std::uint8_t ageLevel(std::uint32_t minutes) {
    constexpr std::uint32_t kLimits[] = {10, 30, 60, 120, 240, 480, 1440};
    std::uint8_t l = 0;
    while (l < 7 && minutes >= kLimits[l]) ++l;
    return l;
}

} // namespace

Talk::Talk(VillageSimulation& village, TalkBook book, std::uint64_t seed, TalkOptions options)
    : village_(village), jobs_(village.jobSystem() ? *village.jobSystem() : alone_), seed_(seed), options_(options), book_(std::move(book)),
      scan_(book_.rules), sorted_(book_.rules), bits_(book_.rules), seats_(village), source_(village, seed, options.eventsPerDay), memories_(village.agentCount()),
      talkingIn_(village.agentCount(), kNone), lastTalk_(village.agentCount(), kNone) {}

bool Talk::wantsToTalk(std::uint32_t id) const {
    if (talkingIn_[id] != kNone) return false;
    if (lastTalk_[id] == kNone) return true;
    const float minutes = static_cast<float>(village_.tick() - lastTalk_[id]) / static_cast<float>(kTicksPerMinute);
    return (1.0f - village_.needs(id).social) + minutes / kRestMinutes >= 1.0f;
}

void Talk::startConversation(std::uint32_t id) {
    const std::uint32_t object = seats_.seatOf(id);
    if (object == kNone || !wantsToTalk(id)) return;
    std::uint32_t there[Seats::kMostPlaces];
    std::uint32_t count = seats_.sitting(object, there);
    count = static_cast<std::uint32_t>(std::remove_if(there, there + count, [&](std::uint32_t who) { return who == id || !wantsToTalk(who); }) - there);
    if (count == 0) return;
    const std::uint32_t now = village_.tick();
    Conversation c;
    c.first = id;
    c.second = there[rng::bits(seed_, id, now, steer::kVillageBase + kPartner) % count];
    c.object = object;
    c.number = started_++;
    c.length = static_cast<std::uint8_t>(kShortest + rng::bits(seed_, id, now, steer::kVillageBase + kLength) % (kLongest - kShortest + 1));
    c.phase = static_cast<std::uint8_t>(now % kTicksPerMinute);
    std::uint32_t slot;
    if (free_.empty()) {
        slot = static_cast<std::uint32_t>(conversations_.size());
        conversations_.push_back(c);
    } else {
        slot = free_.back();
        free_.pop_back();
        conversations_[slot] = c;
    }
    talkingIn_[c.first] = talkingIn_[c.second] = slot;
    due_[c.phase].push_back(slot);
}

void Talk::endConversation(std::uint32_t slot) {
    Conversation& c = conversations_[slot];
    for (const std::uint32_t id : {c.first, c.second}) {
        talkingIn_[id] = kNone;
        lastTalk_[id] = village_.tick();
    }
    std::vector<std::uint32_t>& due = due_[c.phase];
    due.erase(std::find(due.begin(), due.end(), slot));
    c = {};
    free_.push_back(slot);
}

// The news this person would most like to tell the other one, among what they remember.
const Memory* Talk::bestNews(const Conversation& c, std::uint64_t random) const {
    const std::uint32_t speaker = c.speaker(), listener = c.listener(), now = village_.tick();
    const Memory* best = nullptr;
    std::int64_t bestScore = 0;
    for (const Memory& m : memories_.of(speaker)) {
        const Event& e = events()[m.event];
        const std::uint32_t minutes = (now - e.tick) / kTicksPerMinute;
        // Not to someone known to know: they told it, were just told, or it happened to them.
        if (m.source == listener || m.lastTold == listener || m.event == c.event || (e.involves(listener))) continue;
        if (minutes > kStaleMinutes || m.told >= kMostTold) continue;
        const std::int64_t score = std::int64_t{240} * importance(e.kind) - minutes - std::int64_t{120} * m.told +
                                   static_cast<std::int64_t>(rng::splitmix64(random ^ m.event) % 60) + 10'000;
        if (!best || score > bestScore) {
            best = &m;
            bestScore = score;
        }
    }
    return best;
}

Talk::Subject Talk::choose(const Conversation& c, std::uint64_t random) const {
    const std::uint32_t left = c.length - c.said; // this line included
    if (c.said < 2) return {Topic::Greeting};
    if (left == 1) return {Topic::Goodbye};
    const bool even = (random >> 63) == 0;
    if (c.topic == Topic::News) {
        // Nobody asks someone who was there who told them.
        const bool ask = left > 2 && !c.listenerKnew && c.mouths > 0 && even;
        return {ask ? Topic::WhoToldYou : Topic::Reaction, c.event};
    }
    if (c.topic == Topic::WhoToldYou) {
        if (const Memory* m = memories_.find(c.speaker(), c.event)) return {Topic::Answer, c.event, m};
        return {}; // forgotten since
    }
    if (c.topic == Topic::Answer) return {Topic::Reaction, c.event};
    if (left > 2) { // time for an answer
        if (const Memory* m = bestNews(c, random)) return {Topic::News, m->event, m};
        if (c.topic != Topic::AskNews && even) return {Topic::AskNews};
    }
    return {};
}

Context Talk::contextOf(const Conversation& c, const Subject& s) const {
    Context context{};
    const auto set = [&](Fact fact, std::uint32_t value) {
        context[static_cast<std::size_t>(fact)] = static_cast<std::uint8_t>(std::min<std::uint32_t>(value, kFactValues[static_cast<std::size_t>(fact)] - 1u));
    };
    const std::uint32_t speaker = c.speaker(), listener = c.listener(), now = village_.tick();
    set(Fact::Topic, static_cast<std::uint32_t>(s.topic));
    if (s.event != kNone) {
        const Event& e = events()[s.event];
        set(Fact::EventKind, static_cast<std::uint32_t>(e.kind));
        set(Fact::EventPlace, static_cast<std::uint32_t>(e.place));
        set(Fact::NewsAge, ageLevel((now - e.tick) / kTicksPerMinute));
        set(Fact::SpeakerInvolved, e.involves(speaker));
        set(Fact::ListenerInvolved, e.involves(listener));
        set(Fact::Mouths, s.memory ? s.memory->mouths : c.mouths);
        set(Fact::Firsthand, s.memory ? s.memory->source == speaker : s.topic == Topic::Reaction && c.listenerSaw);
        set(Fact::AlreadyKnew, s.topic == Topic::Reaction && c.listenerKnew);
    }
    // Affinities, jobs and moods come with the relations (B3c): they stay at 0 here, but for the affinity, in the middle.
    set(Fact::Affinity, 2);
    const auto temper = [&](std::uint32_t id) { return static_cast<std::uint32_t>(rng::bits(seed_, id, 0, steer::kVillageBase + kTemper) % 8); };
    set(Fact::SpeakerTemper, temper(speaker));
    set(Fact::ListenerTemper, temper(listener));
    const Needs& n = village_.needs(speaker);
    set(Fact::Hunger, level(n.hunger));
    set(Fact::Sleep, level(n.sleep));
    set(Fact::Social, level(n.social));
    set(Fact::Clean, level(n.clean));
    const SmartObject& object = village_.village().objects[c.object];
    set(Fact::Place, static_cast<std::uint32_t>(village_.village().buildings[object.building].role));
    set(Fact::Hour, village_.minuteOfDay() / 60);
    set(Fact::AtTable, object.kind == ObjectKind::Table);
    std::uint32_t there[Seats::kMostPlaces];
    set(Fact::Crowd, seats_.sitting(c.object, there) - 1);
    set(Fact::LineNumber, c.said);
    set(Fact::PreviousTopic, static_cast<std::uint32_t>(c.topic));
    return context;
}

std::uint32_t Talk::pick(const Context& context, std::uint64_t random) const {
    switch (options_.picker) {
    case PickerKind::Scan: return scan_.pick(context, random);
    case PickerKind::Sorted: return sorted_.pick(context, random);
    case PickerKind::Bits: return bits_.pick(context, random);
    }
    return kNoRule;
}

Line Talk::say(const Conversation& c) const {
    const auto draw = [&](std::uint32_t stream) { return rng::bits(seed_, c.speaker(), village_.tick(), steer::kVillageBase + stream); };
    const Subject s = choose(c, draw(kTopicDraw));
    Line line{c.number, c.speaker(), c.listener(), c.object, s.topic, pick(contextOf(c, s), draw(kRuleDraw)), s.event};
    if (s.memory) line.source = s.memory->source;
    line.knew = s.topic == Topic::Reaction && c.listenerKnew;
    line.saw = s.topic == Topic::Reaction && c.listenerSaw;
    return line;
}

void Talk::apply(std::uint32_t slot, const Line& line) {
    Conversation& c = conversations_[slot];
    if (line.topic == Topic::News) {
        Memory& mine = *memories_.find(line.speaker, line.event);
        mine.told = static_cast<std::uint8_t>(std::min(255, mine.told + 1));
        mine.lastTold = line.listener;
        const Memory* known = memories_.find(line.listener, line.event);
        c.mouths = mine.mouths;
        c.listenerKnew = known != nullptr;
        c.listenerSaw = known && known->source == line.listener;
        memories_.learn(line.listener, {mine.event, static_cast<std::uint8_t>(std::min(255, mine.mouths + 1)), 0, line.speaker, village_.tick(), kNone},
                        events());
    }
    c.topic = line.topic;
    if (line.event != kNone) c.event = line.event; // still in mind afterwards: nobody tells it again at once
    for (const std::uint32_t v : {line.conversation, line.speaker, line.listener, line.rule, line.event, line.source}) said_.u32(v);
    if (++c.said == c.length) endConversation(slot);
}

void Talk::step() {
    const std::uint32_t now = village_.tick();
    for (const std::uint32_t id : village_.departed())
        if (talkingIn_[id] != kNone) endConversation(talkingIn_[id]);
    seats_.update();

    const std::size_t before = events().size();
    source_.update(seats_);
    for (std::size_t e = before; e < events().size(); ++e) {
        findWitnesses(village_, events()[e], witnesses_);
        if (options_.omniscient) {
            witnesses_.resize(village_.agentCount());
            for (std::uint32_t id = 0; id < village_.agentCount(); ++id) witnesses_[id] = id;
        }
        for (const std::uint32_t id : witnesses_) memories_.learn(id, {static_cast<std::uint16_t>(e), 0, 0, id, now, kNone}, events());
    }

    for (std::uint32_t id = now % kTicksPerMinute; id < village_.agentCount(); id += kTicksPerMinute) startConversation(id);

    const std::vector<std::uint32_t> due = due_[now % kTicksPerMinute]; // those that end leave the list
    const auto count = static_cast<std::uint32_t>(due.size());
    lines_.resize(count);
    jobs_.run((count + kLinesPerTask - 1) / kLinesPerTask, [&](std::uint32_t task, std::uint32_t) {
        for (std::uint32_t i = task * kLinesPerTask; i < std::min(count, (task + 1) * kLinesPerTask); ++i) lines_[i] = say(conversations_[due[i]]);
    });
    for (std::uint32_t i = 0; i < count; ++i) apply(due[i], lines_[i]);
}

std::uint64_t Talk::stateHash() const {
    Fnv1a64 h;
    h.u32(static_cast<std::uint32_t>(said_.value()));
    h.u32(static_cast<std::uint32_t>(said_.value() >> 32));
    for (std::uint32_t id = 0; id < village_.agentCount(); ++id) {
        for (const Memory& m : memories_.of(id))
            for (const std::uint32_t v : {std::uint32_t{m.event}, std::uint32_t{m.mouths}, std::uint32_t{m.told}, m.source, m.learned, m.lastTold}) h.u32(v);
        h.u32(talkingIn_[id] == kNone ? kNone : conversations_[talkingIn_[id]].number);
        h.u32(lastTalk_[id]);
    }
    return h.value();
}

} // namespace throng::village
