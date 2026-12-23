#pragma once

#include "sim/village/talk_book.h"
#include "sim/village/talk_memory.h"
#include "sim/village/talk_relations.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Track B3: people who sit at the same table or bench talk two by two, and tell each other what they saw or heard. This layer reads
// the village and never changes it: with or without it, everyone has the same day.
//
// A tick, after the one of the village:
//   1. conversations end when someone leaves; events happen, and their witnesses remember them;
//   2. those whose turn it is (once a minute) may start to talk with someone free at their table;
//   3. lines are chosen in parallel, reading only: 5 to 8 per conversation, in turn, one per minute of the village: greetings, then
//      exchanges (some news or small talk, and what the other one answers), then a goodbye that never cuts an exchange;
//   4. what they change (memories, relations, moods, the end of the conversation) is applied on one thread, in the order of the conversations.
//
// Whoever speaks only uses what is in their own memory, and what was said in the conversation. sim/village/talk_checker.h verifies it
// without looking at the memories.

namespace throng::village {

struct Conversation {
    std::uint32_t first = kNone, second = kNone; // the one who started, and the other; kNone: free slot
    std::uint32_t object = kNone;                // where both sit
    std::uint32_t number = 0;                    // since the start
    std::uint8_t length = 0, said = 0;           // lines: wanted (an exchange that has begun gets to its end), up to now
    std::uint8_t phase = 0;                      // tick of the minute when its lines come
    // The last line.
    Topic topic = Topic::Greeting;
    Tone tone = Tone::Plain;
    SmallSubject subject = SmallSubject::Work;
    std::uint8_t subjects = 0;    // of small talk, already used: one bit each
    bool asked = false;           // one of them asked for news
    bool waiting = false;         // the last line asks something
    std::uint32_t event = kNone;  // what they speak of, kNone if nothing
    std::uint8_t mouths = 0;      // the news went through before the one who told it
    bool listenerKnew = false;    // before being told
    bool listenerSaw = false;     // knew, as a witness

    std::uint32_t speaker() const { return said % 2 == 0 ? first : second; } // of the next line
    std::uint32_t listener() const { return said % 2 == 0 ? second : first; }
};

// A line, and what the one who says it claims to know.
struct Line {
    std::uint32_t conversation = 0; // its number
    std::uint32_t speaker = kNone, listener = kNone, object = kNone;
    Topic topic = Topic::Greeting;
    std::uint32_t rule = kNoRule;
    std::uint32_t text = 0;         // one of those of the rule
    SmallSubject subject = SmallSubject::Work; // small talk and replies
    std::uint32_t event = kNone;    // the line is about it
    std::uint32_t source = kNone;   // news and answers: who the speaker has it from, themselves for a witness
    bool knew = false;              // reactions: "I knew"
    bool saw = false;               // reactions: "I was there"
    std::uint8_t detail = 0;        // news: the one they tell, as in Event
    bool slip = false;              // news: it is not the one they remember
    std::uint8_t mouths = 0;        // news: those it went through, the speaker included
};

enum class PickerKind : std::uint8_t { Scan, Sorted, Bits };

struct TalkOptions {
    PickerKind picker = PickerKind::Scan;
    std::uint32_t eventsPerDay = 0; // 0: one for kPeoplePerEvent inhabitants
    std::uint32_t slips = 0; // track B4: tellings out of 1,000 where the speaker gets the detail wrong
    bool omniscient = false; // the control: everyone remembers every event as if they had seen it
};

class Talk {
public:
    // `village` must outlive this. Lines are chosen on its threads.
    Talk(VillageSimulation& village, TalkBook book, std::uint64_t seed, TalkOptions options = {});

    void step(); // after each step of the village

    const TalkBook& book() const { return book_; }
    std::uint32_t people() const { return village_.agentCount(); }
    const std::vector<Event>& events() const { return source_.all(); }
    const std::vector<Line>& lines() const { return lines_; } // of the last step
    const std::vector<Conversation>& conversations() const { return conversations_; } // free slots included
    const Memories& memories() const { return memories_; }
    const Relations& relations() const { return relations_; }
    std::uint32_t jobOf(std::uint32_t id) const { return trades_[id]; } // the same for everyone in a workshop; the names are in talk_book.cpp
    Mood moodOf(std::uint32_t id) const;
    bool isTalking(std::uint32_t id) const { return talkingIn_[id] != kNone; }
    std::uint64_t started() const { return started_; }

    // The other control: a memory that nobody could have. Returns false if the person knew.
    bool plant(std::uint32_t id, std::uint32_t event) { return memories_.learn(id, {static_cast<std::uint16_t>(event), 0, 0, events()[event].detail, id, village_.tick(), kNone}, events()); }
    // And a third one: this person now believes something else about the event, that nobody told them. Returns false if they did not know of it.
    bool twist(std::uint32_t id, std::uint32_t event);

    std::uint64_t stateHash() const;

private:
    struct Choice {
        Topic topic = Topic::SmallTalk;
        std::uint32_t event = kNone;
        const Memory* memory = nullptr; // what the speaker knows about it; reactions have none
        SmallSubject subject = SmallSubject::Work;
    };
    bool wantsToTalk(std::uint32_t id) const;
    void startConversation(std::uint32_t id);
    void endConversation(std::uint32_t slot);
    void giveJobs();
    void meetNeighbors();
    void setMood(std::uint32_t id, Mood mood, std::uint32_t minutes);
    Choice smallTalk(const Conversation& c, std::uint64_t random) const;
    Choice choose(const Conversation& c, std::uint64_t random) const;
    const Memory* bestNews(const Conversation& c, std::uint64_t random) const;
    Context contextOf(const Conversation& c, const Choice& choice) const;
    std::uint32_t pick(const Context& context, std::uint64_t random) const;
    std::uint32_t pickText(std::uint32_t rule, std::uint32_t speaker, std::uint32_t listener, std::uint64_t random) const;
    Line say(const Conversation& c) const;
    void apply(std::uint32_t slot, const Line& line);

    VillageSimulation& village_;
    JobSystem alone_{1};
    JobSystem& jobs_;
    std::uint64_t seed_;
    TalkOptions options_;
    TalkBook book_;
    ScanPicker scan_;
    SortedPicker sorted_;
    BitPicker bits_;
    Seats seats_;
    EventSource source_;
    Memories memories_;
    Relations relations_;
    std::vector<std::uint8_t> trades_; // by person

    struct Feeling {
        Mood mood = Mood::Fine;
        std::uint32_t until = 0; // tick
    };
    std::vector<Feeling> feelings_; // by person
    // By person: the last texts they said or heard, so that they do not come back at once.
    static constexpr std::uint32_t kRecent = 24;
    struct Recent {
        std::array<std::uint16_t, kRecent> texts;
        std::uint8_t next = 0;
    };
    std::vector<Recent> recent_;

    std::vector<Conversation> conversations_;
    std::vector<std::uint32_t> free_;                 // slots
    std::vector<std::uint32_t> talkingIn_;            // by person: slot, kNone
    std::vector<std::uint32_t> lastTalk_;             // by person: tick of the end of the last one, kNone
    std::vector<std::uint32_t> due_[kTicksPerMinute]; // slots, by tick of the minute when their lines come, in the order they started
    std::vector<Line> lines_;
    std::vector<std::uint32_t> witnesses_;
    std::uint32_t started_ = 0;
    Fnv1a64 said_; // every line since the start
};

} // namespace throng::village
