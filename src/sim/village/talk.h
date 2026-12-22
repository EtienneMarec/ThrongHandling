#pragma once

#include "sim/village/talk_book.h"
#include "sim/village/talk_memory.h"

#include <cstdint>
#include <span>
#include <vector>

// Track B3: people who sit at the same table or bench talk two by two, and tell each other what they saw or heard. This layer reads
// the village and never changes it: with or without it, everyone has the same day.
//
// A tick, after the one of the village:
//   1. conversations end when someone leaves; events happen, and their witnesses remember them;
//   2. those whose turn it is (once a minute) may start to talk with someone free at their table;
//   3. lines are chosen in parallel, reading only: 4 to 8 per conversation, in turn, one per minute of the village;
//   4. what they change (memories, the end of the conversation) is applied on one thread, in the order of the conversations.
//
// Whoever speaks only uses what is in their own memory, and what was said in the conversation. sim/village/talk_checker.h verifies it
// without looking at the memories.

namespace throng::village {

struct Conversation {
    std::uint32_t first = kNone, second = kNone; // the one who started, and the other; kNone: free slot
    std::uint32_t object = kNone;                // where both sit
    std::uint32_t number = 0;                    // since the start
    std::uint8_t length = 0, said = 0;           // lines: in total, up to now
    std::uint8_t phase = 0;                      // tick of the minute when its lines come
    // The last line.
    Topic topic = Topic::Greeting;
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
    std::uint32_t event = kNone;    // the line is about it
    std::uint32_t source = kNone;   // news and answers: who the speaker has it from, themselves for a witness
    bool knew = false;              // reactions: "I knew"
    bool saw = false;               // reactions: "I was there"
};

enum class PickerKind : std::uint8_t { Scan, Sorted, Bits };

struct TalkOptions {
    PickerKind picker = PickerKind::Scan;
    std::uint32_t eventsPerDay = kEventsPerDay;
    bool omniscient = false; // the control: everyone remembers every event as if they had seen it
};

class Talk {
public:
    // `village` must outlive this. Lines are chosen on its threads.
    Talk(VillageSimulation& village, TalkBook book, std::uint64_t seed, TalkOptions options = {});

    void step(); // after each step of the village

    const TalkBook& book() const { return book_; }
    const std::vector<Event>& events() const { return source_.all(); }
    const std::vector<Line>& lines() const { return lines_; } // of the last step
    const std::vector<Conversation>& conversations() const { return conversations_; } // free slots included
    const Memories& memories() const { return memories_; }
    std::uint64_t started() const { return started_; }

    // The other control: a memory that nobody could have. Returns false if the person knew.
    bool plant(std::uint32_t id, std::uint32_t event) { return memories_.learn(id, {static_cast<std::uint16_t>(event), 0, 0, id, village_.tick(), kNone}, events()); }

    std::uint64_t stateHash() const;

private:
    struct Subject {
        Topic topic = Topic::SmallTalk;
        std::uint32_t event = kNone;
        const Memory* memory = nullptr; // what the speaker knows about it; reactions have none
    };
    bool wantsToTalk(std::uint32_t id) const;
    void startConversation(std::uint32_t id);
    void endConversation(std::uint32_t slot);
    Subject choose(const Conversation& c, std::uint64_t random) const;
    const Memory* bestNews(const Conversation& c, std::uint64_t random) const;
    Context contextOf(const Conversation& c, const Subject& subject) const;
    std::uint32_t pick(const Context& context, std::uint64_t random) const;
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
