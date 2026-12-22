#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Track B3: which line does someone say? What is true at that moment is a list of small integers, the facts (Context). A rule
// is a list of criteria, "this fact is between lo and hi", and stands for a line. Among the rules whose criteria are all met, the
// one with the most criteria wins; ties are drawn at random. The idea comes from Elan Ruskin's talk on the dialog of Valve's
// games (GDC 2012); this code is written from the idea alone.
//
// Three ways to find the rule, which must agree on every context (tests/test_talk_rules.cpp).

namespace throng::village {

enum class Fact : std::uint8_t {
    Topic, // what the line is for: greeting, news, question, goodbye...
    // The news talked about.
    EventKind, Firsthand, Mouths, NewsAge, EventPlace, AlreadyKnew, SpeakerInvolved, ListenerInvolved,
    // The two people.
    Affinity, TimesMet, LastTalk, SpeakerJob, ListenerJob, SameWorkplace, SameHome, SpeakerTemper, ListenerTemper,
    // The one who speaks, from 0 (urgent) to 3 (satisfied).
    Hunger, Sleep, Social, Clean,
    // Around them, and what was just said.
    Place, Hour, AtTable, Crowd, LineNumber, PreviousTopic, PreviousTone, SpeakerMood, ListenerMood,
    Subject, // of the small talk: work, food...
    Count
};
inline constexpr std::uint32_t kFacts = static_cast<std::uint32_t>(Fact::Count);

// A fact goes from 0 to kFactValues[fact] - 1.
inline constexpr std::array<std::uint8_t, kFacts> kFactValues = {
    10,
    8, 2, 8, 8, 4, 2, 2, 2,
    5, 4, 4, 8, 8, 2, 2, 8, 8,
    4, 4, 4, 4,
    4, 24, 2, 4, 8, 10, 4, 4, 4,
    8};

using Context = std::array<std::uint8_t, kFacts>;

struct Criterion {
    Fact fact;
    std::uint8_t lo, hi; // both included
};
inline bool meets(const Context& context, const Criterion& c) {
    const std::uint8_t v = context[static_cast<std::size_t>(c.fact)];
    return v >= c.lo && v <= c.hi;
}

inline constexpr std::uint32_t kNoRule = 0xFFFFFFFFu;

class RuleBook {
public:
    // Gives back the number of the rule: 0, 1, 2... Throws std::invalid_argument if a criterion is empty, out of range, or if a
    // fact comes twice.
    std::uint32_t add(std::span<const Criterion> criteria);

    std::uint32_t size() const { return static_cast<std::uint32_t>(first_.size() - 1); }
    std::span<const Criterion> criteria(std::uint32_t rule) const {
        return {criteria_.data() + first_[rule], first_[rule + 1] - first_[rule]};
    }
    std::size_t bytes() const { return first_.size() * sizeof first_[0] + criteria_.size() * sizeof criteria_[0]; }

private:
    std::vector<std::uint32_t> first_{0};
    std::vector<Criterion> criteria_;
};

// Every picker gives back the winning rule, or kNoRule. `random` settles the ties: each tied rule has the same chance, whatever
// the order in which they are found.

// The reference: tries every rule.
class ScanPicker {
public:
    explicit ScanPicker(const RuleBook& book) : book_(&book) {}
    std::uint32_t pick(const Context& context, std::uint64_t random) const;
    std::size_t bytes() const { return book_->bytes(); }

private:
    const RuleBook* book_;
};

// One list of rules per topic, the most criteria first: stops as soon as the rules left have fewer than the one found. In a rule,
// the criterion that is met the least often comes first.
class SortedPicker {
public:
    explicit SortedPicker(const RuleBook& book);
    std::uint32_t pick(const Context& context, std::uint64_t random) const;
    std::size_t bytes() const { return entries_.size() * sizeof entries_[0] + criteria_.size() * sizeof criteria_[0]; }

private:
    struct Entry {
        std::uint32_t rule, first; // criteria_[first ..), without the one on the topic
        std::uint16_t tests;       // how many
        std::uint16_t rank;        // criteria of the rule, the one on the topic included
    };
    std::array<std::uint32_t, kFactValues[0] + 1> start_{}; // by topic
    std::vector<Entry> entries_;
    std::vector<Criterion> criteria_;
};

// One bit per rule for every value of every fact: set if the rule accepts it. The rules that match are the AND of one row per
// fact, 256 rules at a time, the most criteria first.
class BitPicker {
public:
    explicit BitPicker(const RuleBook& book);
    std::uint32_t pick(const Context& context, std::uint64_t random) const;
    std::size_t bytes() const { return (bits_.size() + rules_.size() + ranks_.size()) * sizeof bits_[0]; }

private:
    static constexpr std::uint32_t kWords = 8; // of 32 bits: a block of 256 rules
    struct Row {
        std::uint32_t fact, first; // row of its value 0
    };
    std::vector<Row> used_;            // facts that some rule looks at, the most used first
    std::uint32_t rowsPerBlock_ = 0;
    std::vector<std::uint32_t> bits_;  // [block][row][word]
    std::vector<std::uint32_t> rules_, ranks_; // by position: rule, number of criteria
};

// Made-up books and contexts, to measure sizes nobody wrote. Rule 0 has no criterion, so that something always matches; the others have
// 1 to 8, mostly on the first facts of the list.
RuleBook makeUpRules(std::uint32_t rules, std::uint64_t seed);
// All facts at random; then, if `aimed`, changed to meet every criterion of a rule drawn at random. Without it, precise rules hardly
// ever match.
Context makeUpContext(const RuleBook& book, bool aimed, std::uint64_t seed, std::uint32_t id);

} // namespace throng::village
