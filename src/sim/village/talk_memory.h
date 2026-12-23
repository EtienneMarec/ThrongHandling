#pragma once

#include "sim/village/talk_events.h"

#include <cstdint>
#include <span>
#include <vector>

// Track B3: what everyone remembers. An event is remembered with where it comes from: seen, or told by someone.

namespace throng::village {

struct Memory {
    std::uint16_t event = 0;       // index in EventSource::all()
    std::uint8_t mouths = 0;       // it went through before getting here; 0 for a witness
    std::uint8_t told : 4 = 0;     // times this person told it
    std::uint8_t detail : 4 = 0;   // what they believe was stolen, lost, sung...: Event::detail, unless somebody got it wrong (track B4)
    std::uint32_t source = kNone;  // who told it; oneself for a witness
    std::uint32_t learned = 0;     // tick
    std::uint32_t lastTold = kNone; // the last person it was told to
};
static_assert(sizeof(Memory) == 16);

inline constexpr std::uint32_t kMemories = 16;

class Memories {
public:
    explicit Memories(std::uint32_t inhabitants) : slots_(std::size_t{inhabitants} * kMemories), count_(inhabitants, 0) {}

    std::span<const Memory> of(std::uint32_t id) const { return {&slots_[std::size_t{id} * kMemories], count_[id]}; }
    std::span<Memory> of(std::uint32_t id) { return {&slots_[std::size_t{id} * kMemories], count_[id]}; }
    const Memory* find(std::uint32_t id, std::uint32_t event) const {
        for (const Memory& m : of(id))
            if (m.event == event) return &m;
        return nullptr;
    }
    Memory* find(std::uint32_t id, std::uint32_t event) {
        return const_cast<Memory*>(static_cast<const Memories*>(this)->find(id, event));
    }
    // Adds what this person did not know. When the memory is full, the least important goes, the oldest one among equals.
    // Returns false if that was the new one, or if the event was known.
    bool learn(std::uint32_t id, const Memory& memory, std::span<const Event> events) {
        if (find(id, memory.event)) return false;
        if (count_[id] < kMemories) {
            slots_[std::size_t{id} * kMemories + count_[id]++] = memory;
            return true;
        }
        const auto worse = [&](const Memory& a, const Memory& b) {
            const std::uint32_t ia = importance(events[a.event].kind), ib = importance(events[b.event].kind);
            return ia != ib ? ia < ib : a.learned != b.learned ? a.learned < b.learned : a.event < b.event;
        };
        Memory* worst = nullptr;
        for (Memory& m : of(id))
            if (!worst || worse(m, *worst)) worst = &m;
        ++forgotten_;
        const bool refused = worse(memory, *worst);
        untold_ += (refused ? memory : *worst).told == 0;
        if (refused) return false;
        *worst = memory;
        return true;
    }
    std::uint64_t forgotten() const { return forgotten_; }
    std::uint64_t forgottenUntold() const { return untold_; } // part of them never told to anybody

private:
    std::vector<Memory> slots_;
    std::vector<std::uint8_t> count_;
    std::uint64_t forgotten_ = 0, untold_ = 0;
};

} // namespace throng::village
