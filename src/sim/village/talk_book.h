#pragma once

#include "sim/village/talk_events.h"
#include "sim/village/talk_rules.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Track B3: the rules of data/talk_rules.txt with their texts. The file is compiled into the program (cmake/EmbedText.cmake).

namespace throng::village {

enum class Topic : std::uint8_t { Greeting, News, Reaction, WhoToldYou, Answer, AskNews, NoNews, SmallTalk, Reply, Goodbye };
inline constexpr std::uint32_t kTopics = 10;
inline constexpr std::uint32_t kJobs = 8;
static_assert(kTopics == kFactValues[static_cast<std::size_t>(Fact::Topic)]);
constexpr bool aboutEvent(Topic t) { return t == Topic::News || t == Topic::Reaction || t == Topic::WhoToldYou || t == Topic::Answer; }

// What a line does to the one who hears it.
enum class Tone : std::uint8_t { Plain, Warm, Cold, Sad };

// The facts with names of their own, in the order of the names in talk_book.cpp.
enum class Temper : std::uint8_t { Plain, Grumpy, Cheerful, Shy, Gossip, Joker, Worrier, Proud };
enum class Mood : std::uint8_t { Fine, Cheerful, Upset, Tired };
enum class Liking : std::uint8_t { Hostile, Cold, Neutral, Friend, Close };
enum class SmallSubject : std::uint8_t { Work, Food, Rest, Home, Here, You, Time, Washing };

struct TalkBook {
    RuleBook rules;
    std::vector<Tone> tones;              // by rule
    std::vector<std::uint32_t> firstText; // by rule: texts[firstText[rule] .. firstText[rule + 1]) say the same thing
    std::vector<std::string> texts;       // at most 65,535
};

// Throws std::invalid_argument, with the number of the line, if the text is not a rule file, if a slot could be wrong where it stands,
// or if a topic has no rule that always fits.
TalkBook parseTalkBook(std::string_view text);
std::string_view villageTalkText(); // data/talk_rules.txt

// What the slots of a text need.
struct Slots {
    std::uint32_t speaker = kNone, listener = kNone, source = kNone;
    const Event* event = nullptr;
    std::uint32_t tick = 0; // now
    std::uint8_t detail = 0xFF; // of the event, as the speaker tells it; 0xFF: as it was
};
std::string_view jobName(std::uint32_t job);
std::string nameOf(std::uint32_t id);      // different for the first 10,000
std::string firstNameOf(std::uint32_t id); // what people are called when spoken to
std::string fillSlots(std::string_view text, const Slots& slots);

} // namespace throng::village
