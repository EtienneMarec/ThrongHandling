#include "sim/village/talk.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <algorithm>
#include <utility>

namespace throng::village {

namespace {

// Streams, added to steer::kVillageBase.
constexpr std::uint32_t kPartner = 43, kLength = 44, kTopicDraw = 45, kRuleDraw = 46, kTemper = 47, kJob = 49, kTextDraw = 50, kFirstAffinity = 51,
                        kSlip = 52;

constexpr std::uint32_t kShortest = 4, kLongest = 8; // lines wanted; none has more than kLongest
constexpr float kRestMinutes = 20.0f;   // after this long without talking, anybody wants to; lonely people sooner
constexpr std::uint32_t kLinesPerTask = 8;
constexpr std::uint32_t kStaleMinutes = 2 * kMinutesPerDay; // older news interests nobody
constexpr std::uint32_t kMostTold = 5;  // people tire of telling the same thing
constexpr std::uint32_t kNeighbors = 4; // known from the start: so many at home, and as many at work
constexpr std::uint32_t kToneMinutes = 30, kEventMinutes = 180; // how long a mood lasts after a line, after an event
constexpr float kTired = 0.2f; // of the need for sleep

// What the one who hears a line then thinks of the one who said it.
constexpr std::int32_t kToneLiking[] = {0, 3, -5, 1};
constexpr std::int32_t kTalkLiking = 1;                        // for each other, after a conversation that got to its end
constexpr std::int32_t kQuarrelLiking = -30, kFightLiking = -60;

std::uint8_t level(float need) { return static_cast<std::uint8_t>(std::min(3.0f, need * 4.0f)); } // 0 (urgent) to 3

std::uint8_t ageLevel(std::uint32_t minutes) {
    constexpr std::uint32_t kLimits[] = {10, 30, 60, 120, 240, 480, 1440};
    std::uint8_t l = 0;
    while (l < 7 && minutes >= kLimits[l]) ++l;
    return l;
}

Liking likingOf(std::int32_t affinity) {
    return affinity < -25 ? Liking::Hostile : affinity < 0 ? Liking::Cold : affinity < 25 ? Liking::Neutral : affinity < 60 ? Liking::Friend : Liking::Close;
}

std::uint32_t dayOf(std::uint32_t tick) { return (kStartMinute + tick / kTicksPerMinute) / kMinutesPerDay; }

} // namespace

Talk::Talk(VillageSimulation& village, TalkBook book, std::uint64_t seed, TalkOptions options)
    : village_(village), jobs_(village.jobSystem() ? *village.jobSystem() : alone_), seed_(seed), options_(options), book_(std::move(book)),
      scan_(book_.rules), sorted_(book_.rules), bits_(book_.rules), seats_(village), source_(village, seed, options.eventsPerDay ? options.eventsPerDay : village.agentCount() / kPeoplePerEvent),
      memories_(village.agentCount()),
      relations_(village.agentCount()), feelings_(village.agentCount()), recent_(village.agentCount()),
      talkingIn_(village.agentCount(), kNone), lastTalk_(village.agentCount(), kNone) {
    for (Recent& r : recent_) r.texts.fill(0xFFFF);
    giveJobs();
    meetNeighbors();
}

// People know some of those they live and work with, and have talked with them before. Ids that share a building know the next ones of
// the list, in a circle.
void Talk::meetNeighbors() {
    const Village& v = village_.village();
    std::vector<std::vector<std::uint32_t>> inside(v.buildings.size());
    for (const bool home : {true, false}) {
        for (auto& people : inside) people.clear();
        for (std::uint32_t id = 0; id < village_.agentCount(); ++id)
            inside[v.objects[home ? v.inhabitants[id].bed : v.inhabitants[id].workplace].building].push_back(id);
        for (const auto& people : inside) {
            const auto count = static_cast<std::uint32_t>(people.size());
            for (std::uint32_t i = 0; i < count; ++i)
                for (std::uint32_t k = 1; k <= kNeighbors / 2; ++k)
                    for (const std::uint32_t j : {(i + k) % count, (i + count - k % count) % count}) {
                        if (j == i || relations_.find(people[i], people[j])) continue;
                        const std::uint64_t random = rng::bits(seed_, people[i], people[j], steer::kVillageBase + kFirstAffinity);
                        Acquaintance& a = relations_.meet(people[i], people[j], static_cast<std::int32_t>(random % 100) - 25);
                        a.talks = static_cast<std::uint16_t>(2 + (random >> 32) % 8);
                    }
        }
    }
}

// One trade per workshop, each in turn from a place drawn by the seed, so that no trade takes over the village.
void Talk::giveJobs() {
    const Village& v = village_.village();
    std::vector<std::uint8_t> byBuilding(v.buildings.size(), 0);
    auto next = static_cast<std::uint32_t>(rng::bits(seed_, 0, 0, steer::kVillageBase + kJob) % kJobs);
    for (std::size_t b = 0; b < v.buildings.size(); ++b)
        if (v.buildings[b].role == Role::Workshop) byBuilding[b] = static_cast<std::uint8_t>(next++ % kJobs);
    trades_.resize(village_.agentCount());
    for (std::uint32_t id = 0; id < village_.agentCount(); ++id) trades_[id] = byBuilding[v.objects[v.inhabitants[id].workplace].building];
}

Mood Talk::moodOf(std::uint32_t id) const {
    if (feelings_[id].until > village_.tick()) return feelings_[id].mood;
    return village_.needs(id).sleep < kTired ? Mood::Tired : Mood::Fine;
}

void Talk::setMood(std::uint32_t id, Mood mood, std::uint32_t minutes) { feelings_[id] = {mood, village_.tick() + minutes * kTicksPerMinute}; }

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
    const auto affinity = [&](std::uint32_t a, std::uint32_t b) {
        const Acquaintance* known = relations_.find(a, b);
        return known ? std::int32_t{known->affinity} : 0;
    };
    const auto avoids = [&](std::uint32_t who) { return affinity(id, who) < kEnemies || affinity(who, id) < kEnemies; };
    count = static_cast<std::uint32_t>(std::remove_if(there, there + count, [&](std::uint32_t who) { return who == id || !wantsToTalk(who) || avoids(who); }) - there);
    if (count == 0) return;
    const std::uint32_t now = village_.tick();
    // The one they like best, more or less.
    std::uint32_t partner = kNone;
    std::int32_t best = 0;
    for (std::uint32_t k = 0; k < count; ++k) {
        const std::int32_t score = affinity(id, there[k]) + static_cast<std::int32_t>(rng::bits(seed_, id, now + there[k], steer::kVillageBase + kPartner) % 40);
        if (partner == kNone || score > best || (score == best && there[k] < partner)) {
            partner = there[k];
            best = score;
        }
    }
    for (const auto& [a, b] : {std::pair{id, partner}, std::pair{partner, id}}) // a first impression, if they had not met
        relations_.meet(a, b, static_cast<std::int32_t>(rng::bits(seed_, a, b, steer::kVillageBase + kFirstAffinity) % 30) - 10);
    Conversation c;
    c.first = id;
    c.second = partner;
    c.object = object;
    c.number = started_++;
    c.length = static_cast<std::uint8_t>(kShortest + rng::bits(seed_, id, now, steer::kVillageBase + kLength) % (kLongest - kShortest + 1));
    if (likingOf(affinity(id, partner)) == Liking::Hostile || likingOf(affinity(partner, id)) == Liking::Hostile) c.length = kShortest;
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
        Acquaintance& other = relations_.meet(id, id == c.first ? c.second : c.first, 0);
        other.lastTalk = village_.tick();
        other.talks = static_cast<std::uint16_t>(std::min(65535, other.talks + 1));
        if (c.topic == Topic::Goodbye) relations_.like(id, other.who, kTalkLiking);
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
    const Acquaintance* to = relations_.find(speaker, listener);
    const bool trusts = !to || to->affinity >= 0;
    for (const Memory& m : memories_.of(speaker)) {
        const Event& e = events()[m.event];
        const std::uint32_t minutes = (now - e.tick) / kTicksPerMinute;
        // Not to someone known to know: they told it, were just told, or it happened to them.
        if (m.source == listener || m.lastTold == listener || m.event == c.event || e.involves(listener)) continue;
        if (!trusts && e.involves(speaker) && e.kind != EventKind::Birth && e.kind != EventKind::Song) continue; // keeps their troubles for others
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

// What to speak of when there is no news: what they feel or see, but never twice the same subject in a conversation.
Talk::Choice Talk::smallTalk(const Conversation& c, std::uint64_t random) const {
    const Needs& n = village_.needs(c.speaker());
    const Acquaintance* to = relations_.find(c.speaker(), c.listener());
    std::uint32_t weights[8] = {3, n.hunger < 0.5f ? 4u : 1u, moodOf(c.speaker()) == Mood::Tired ? 3u : 1u, 2, 2, to && to->affinity >= 0 ? 4u : 0u, 1,
                                n.clean < 0.5f ? 2u : 0u}; // as in SmallSubject
    std::uint32_t total = 0;
    for (std::uint32_t k = 0; k < 8; ++k) {
        if (c.subjects >> k & 1) weights[k] = 0;
        total += weights[k];
    }
    Choice choice; // at most three subjects in 8 lines: some are always left
    auto left = static_cast<std::uint32_t>(random % total);
    std::uint32_t k = 0;
    while (left >= weights[k]) left -= weights[k++];
    choice.subject = static_cast<SmallSubject>(k);
    return choice;
}

Talk::Choice Talk::choose(const Conversation& c, std::uint64_t random) const {
    const std::uint32_t left = kLongest - c.said; // this line included, at most
    if (c.said < 2) return {Topic::Greeting};
    const bool even = (random >> 63) == 0;
    if (c.topic == Topic::News) {
        // Nobody asks someone who was there who told them.
        const bool ask = left >= 4 && !c.listenerKnew && c.mouths > 0 && even; // then the answer, a reaction, a goodbye
        return {ask ? Topic::WhoToldYou : Topic::Reaction, c.event};
    }
    if (c.topic == Topic::WhoToldYou) {
        if (const Memory* m = memories_.find(c.speaker(), c.event)) return {Topic::Answer, c.event, m};
        return smallTalk(c, random); // forgotten since
    }
    if (c.topic == Topic::Answer) return {Topic::Reaction, c.event};
    const Memory* news = left >= 3 ? bestNews(c, random) : nullptr; // told, then a reaction, a goodbye
    const Choice tell{Topic::News, news ? news->event : kNone, news};
    if (c.topic == Topic::SmallTalk) return news && even && !c.waiting ? tell : Choice{Topic::Reply, kNone, nullptr, c.subject};
    if (c.topic == Topic::AskNews) return news ? tell : Choice{Topic::NoNews};
    // Nothing is left without an answer: the time to part, or to speak of something else.
    if (left < 3 || c.said + 1 >= c.length) return {Topic::Goodbye};
    if (news) return tell;
    if (left >= 4 && !c.asked && even) return {Topic::AskNews};
    return smallTalk(c, random);
}

Context Talk::contextOf(const Conversation& c, const Choice& s) const {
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
    const Acquaintance* mine = relations_.find(speaker, listener);
    const Acquaintance* theirs = relations_.find(listener, speaker);
    set(Fact::Affinity, static_cast<std::uint32_t>(likingOf(mine ? mine->affinity : 0)));
    // Two people never met only if neither remembers the other.
    const std::uint32_t talks = std::max<std::uint32_t>(mine ? mine->talks : 0, theirs && theirs->talks > 0 ? 1 : 0);
    set(Fact::TimesMet, talks < 2 ? talks : talks < 5 ? 2 : 3);
    const std::uint32_t last = mine ? mine->lastTalk : kNone;
    set(Fact::LastTalk, talks == 0 ? 0 : last == kNone ? 3 : std::min(3u, 1 + dayOf(now) - dayOf(last)));
    const Village& v = village_.village();
    const Inhabitant &a = v.inhabitants[speaker], &b = v.inhabitants[listener];
    set(Fact::SpeakerJob, jobOf(speaker));
    set(Fact::ListenerJob, jobOf(listener));
    set(Fact::SameWorkplace, v.objects[a.workplace].building == v.objects[b.workplace].building);
    set(Fact::SameHome, v.objects[a.bed].building == v.objects[b.bed].building);
    set(Fact::SpeakerMood, static_cast<std::uint32_t>(moodOf(speaker)));
    set(Fact::ListenerMood, static_cast<std::uint32_t>(moodOf(listener)));
    set(Fact::PreviousTone, static_cast<std::uint32_t>(c.tone));
    set(Fact::Subject, static_cast<std::uint32_t>(s.subject));
    const auto temper = [&](std::uint32_t id) { return static_cast<std::uint32_t>(rng::bits(seed_, id, 0, steer::kVillageBase + kTemper) % 8); };
    set(Fact::SpeakerTemper, temper(speaker));
    set(Fact::ListenerTemper, temper(listener));
    const Needs& n = village_.needs(speaker);
    set(Fact::Hunger, level(n.hunger));
    set(Fact::Sleep, level(n.sleep));
    set(Fact::Social, level(n.social));
    set(Fact::Clean, level(n.clean));
    const SmartObject& object = v.objects[c.object];
    set(Fact::Place, static_cast<std::uint32_t>(v.buildings[object.building].role));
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

// One of the texts of the rule, among those that neither of the two said or heard lately if there are any.
std::uint32_t Talk::pickText(std::uint32_t rule, std::uint32_t speaker, std::uint32_t listener, std::uint64_t random) const {
    const std::uint32_t first = book_.firstText[rule], end = book_.firstText[rule + 1];
    const auto recent = [&](std::uint32_t text) {
        const auto in = [&](const Recent& r) { return std::find(r.texts.begin(), r.texts.end(), text) != r.texts.end(); };
        return in(recent_[speaker]) || in(recent_[listener]);
    };
    std::uint32_t fresh = 0;
    for (std::uint32_t t = first; t < end; ++t) fresh += !recent(t);
    if (fresh == 0) return first + static_cast<std::uint32_t>(random % (end - first));
    auto left = static_cast<std::uint32_t>(random % fresh);
    for (std::uint32_t t = first;; ++t)
        if (!recent(t) && left-- == 0) return t;
}

Line Talk::say(const Conversation& c) const {
    const auto draw = [&](std::uint32_t stream) { return rng::bits(seed_, c.speaker(), village_.tick(), steer::kVillageBase + stream); };
    const Choice s = choose(c, draw(kTopicDraw));
    Line line{c.number, c.speaker(), c.listener(), c.object, s.topic, pick(contextOf(c, s), draw(kRuleDraw)), 0, s.subject, s.event};
    if (line.rule != kNoRule) line.text = pickText(line.rule, line.speaker, line.listener, draw(kTextDraw));
    if (s.memory) line.source = s.memory->source;
    if (s.topic == Topic::News) {
        line.detail = s.memory->detail;
        line.mouths = static_cast<std::uint8_t>(std::min(255, s.memory->mouths + 1));
        if (options_.slips > 0) {
            const std::uint64_t random = draw(kSlip);
            line.slip = random % 1000 < options_.slips;
            if (line.slip) line.detail = otherDetail(events()[s.event].kind, line.detail, random >> 32);
        }
    }
    line.knew = s.topic == Topic::Reaction && c.listenerKnew;
    line.saw = s.topic == Topic::Reaction && c.listenerSaw;
    return line;
}

void Talk::apply(std::uint32_t slot, const Line& line) {
    Conversation& c = conversations_[slot];
    if (line.topic == Topic::News) {
        Memory& mine = *memories_.find(line.speaker, line.event);
        mine.told = static_cast<std::uint8_t>(std::min(15, mine.told + 1));
        mine.lastTold = line.listener;
        const Memory* known = memories_.find(line.listener, line.event);
        c.mouths = mine.mouths;
        c.listenerKnew = known != nullptr;
        c.listenerSaw = known && known->source == line.listener;
        memories_.learn(line.listener, {mine.event, line.mouths, 0, line.detail, line.speaker, village_.tick(), kNone},
                        events());
    }
    c.topic = line.topic;
    c.tone = line.rule == kNoRule ? Tone::Plain : book_.tones[line.rule];
    c.asked = c.asked || line.topic == Topic::AskNews;
    c.waiting = line.rule != kNoRule && book_.texts[line.text].ends_with('?');
    if (line.topic == Topic::SmallTalk) {
        c.subject = line.subject;
        c.subjects = static_cast<std::uint8_t>(c.subjects | 1u << static_cast<std::uint32_t>(line.subject));
    }
    relations_.like(line.listener, line.speaker, kToneLiking[static_cast<std::size_t>(c.tone)]);
    if (feelings_[line.listener].until <= village_.tick()) {
        if (c.tone == Tone::Warm) setMood(line.listener, Mood::Cheerful, kToneMinutes);
        if (c.tone == Tone::Cold) setMood(line.listener, Mood::Upset, kToneMinutes);
    }
    for (const std::uint32_t id : {line.speaker, line.listener}) {
        Recent& r = recent_[id];
        r.texts[r.next] = static_cast<std::uint16_t>(line.text);
        r.next = static_cast<std::uint8_t>((r.next + 1) % kRecent);
    }
    if (line.event != kNone) c.event = line.event; // still in mind afterwards: nobody tells it again at once
    for (const std::uint32_t v : {line.conversation, line.speaker, line.listener, line.rule, line.text, line.event, line.source}) said_.u32(v);
    if (options_.slips > 0) said_.u32(line.detail);
    ++c.said;
    if (line.topic == Topic::Goodbye) endConversation(slot);
}

void Talk::step() {
    const std::uint32_t now = village_.tick();
    for (const std::uint32_t id : village_.departed())
        if (talkingIn_[id] != kNone) endConversation(talkingIn_[id]);
    seats_.update();

    const std::size_t before = events().size();
    source_.update(seats_);
    for (std::size_t e = before; e < events().size(); ++e) {
        const Event& happened = events()[e];
        findWitnesses(village_, happened, witnesses_);
        setMood(happened.who, happened.kind == EventKind::Birth || happened.kind == EventKind::Song ? Mood::Cheerful : Mood::Upset, kEventMinutes);
        if (happened.other != kNone) {
            if (talkingIn_[happened.who] != kNone && talkingIn_[happened.who] == talkingIn_[happened.other]) endConversation(talkingIn_[happened.who]);
            setMood(happened.other, Mood::Upset, kEventMinutes);
            for (const auto& [a, b] : {std::pair{happened.who, happened.other}, std::pair{happened.other, happened.who}}) {
                Acquaintance& other = relations_.meet(a, b, 0);
                other.talks = std::max<std::uint16_t>(other.talks, 1); // strangers no longer
                relations_.like(a, b, happened.kind == EventKind::Fight ? kFightLiking : kQuarrelLiking);
            }
        }
        if (options_.omniscient) {
            witnesses_.resize(village_.agentCount());
            for (std::uint32_t id = 0; id < village_.agentCount(); ++id) witnesses_[id] = id;
        }
        for (const std::uint32_t id : witnesses_) memories_.learn(id, {static_cast<std::uint16_t>(e), 0, 0, happened.detail, id, now, kNone}, events());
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

bool Talk::twist(std::uint32_t id, std::uint32_t event) {
    Memory* m = memories_.find(id, event);
    if (m) m->detail = otherDetail(events()[event].kind, m->detail, 0) & 15u;
    return m != nullptr;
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
        for (const Acquaintance& a : relations_.of(id))
            for (const std::uint32_t v : {a.who, a.lastTalk, static_cast<std::uint32_t>(a.affinity + 100), std::uint32_t{a.talks}}) h.u32(v);
        h.u32(static_cast<std::uint32_t>(moodOf(id)));
    }
    return h.value();
}

} // namespace throng::village
