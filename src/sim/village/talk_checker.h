#pragma once

#include "sim/village/talk.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

// Track B3: does anybody say what they cannot know? This is the proof of the conversation layer, so it never reads a memory. From what
// anyone could observe (where people are, what they do, the events, who said what to whom) it works out who may have learned what, and
// when, and compares every line with it. The only code shared with the layer is the test "no wall in between" (nav::clearLine).
//
// It lets through someone who says they do not know what they were told: people forget.

namespace throng::village {

class TalkChecker {
public:
    struct Fault {
        std::uint32_t tick = 0;
        Line line;
        std::string what;
    };
    struct Counts {
        std::uint64_t lines = 0, aboutEvents = 0, questions = 0; // questions: "who told you?" answered
        std::uint64_t news = 0, slips = 0; // told; part of them with a slip
        // Lines that break a rule.
        std::uint64_t unknown = 0;     // about an event the speaker neither saw nor heard of
        std::uint64_t falseSource = 0; // from someone who never told it, or seen by someone who was not there
        std::uint64_t falseKnew = 0;   // "I knew", but they did not before
        std::uint64_t misplaced = 0;   // between people who are not using the same object
        std::uint64_t falseDetail = 0; // a detail that they neither saw nor were told, and that is not declared as a slip
        std::uint64_t badConversations = 0; // ticks x conversations between people who are not both there, or with someone in two of them
        std::uint64_t faults() const { return unknown + falseSource + falseKnew + falseDetail + misplaced + badConversations; }
    };

    // Counts from now on: nobody knows anything yet.
    explicit TalkChecker(const VillageSimulation& village) : village_(village), talking_(village.agentCount(), 0) {}

    // After each step of `talk`, with all the events up to now, the lines and the conversations of this tick.
    void check(std::span<const Event> events, std::span<const Line> lines, std::span<const Conversation> conversations);

    const Counts& counts() const { return counts_; }
    const std::vector<Fault>& firstFaults() const { return faults_; } // the first kKept
    // People who may know the event by now, and those who saw it.
    std::uint32_t mayKnow(std::uint32_t event) const;
    bool mayKnow(std::uint32_t event, std::uint32_t id) const { return known_.at(event).since[id] != kNone; }
    std::uint32_t saw(std::uint32_t event) const;

    static constexpr std::size_t kKept = 10;

private:
    struct Known {
        std::vector<std::uint32_t> since;   // by inhabitant: tick when they saw it or first heard of it; kNone
        std::vector<std::uint8_t> witness;  // by inhabitant
        std::vector<std::uint8_t> details;  // by inhabitant: those they saw or were told, one bit each
        std::map<std::uint32_t, std::vector<std::uint32_t>> toldBy; // by inhabitant
    };
    void addEvent(const Event& event);
    bool together(std::uint32_t a, std::uint32_t b, std::uint32_t object) const;
    void fault(std::uint64_t& count, const Line& line, const char* what);

    const VillageSimulation& village_;
    std::vector<Known> known_; // by event
    std::vector<std::uint8_t> talking_;
    Counts counts_;
    std::vector<Fault> faults_;
};

} // namespace throng::village
