#pragma once

#include "sim/village/talk_events.h"
#include "sim/village/talk_rules.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Track B3: the rules of data/talk_rules.txt with their texts. The file is compiled into the program (cmake/EmbedText.cmake).

namespace throng::village {

enum class Topic : std::uint8_t { Greeting, News, Reaction, WhoToldYou, Answer, AskNews, SmallTalk, Goodbye };
inline constexpr std::uint32_t kTopics = 8;
static_assert(kTopics == kFactValues[static_cast<std::size_t>(Fact::Topic)]);
constexpr bool aboutEvent(Topic t) { return t == Topic::News || t == Topic::Reaction || t == Topic::WhoToldYou || t == Topic::Answer; }

struct TalkBook {
    RuleBook rules;
    std::vector<std::string> texts; // by rule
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
};
std::string nameOf(std::uint32_t id);
std::string fillSlots(std::string_view text, const Slots& slots);

} // namespace throng::village
