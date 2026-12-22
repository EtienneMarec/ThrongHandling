#pragma once

#include "sim/village/village.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

// Track B3: who knows whom, and how much they like each other. It goes one way: the other one may see it differently.

namespace throng::village {

struct Acquaintance {
    std::uint32_t who = kNone;
    std::uint32_t lastTalk = kNone; // tick of the end of their last conversation; kNone if they never talked
    std::int16_t affinity = 0;      // from -100 to 100
    std::uint16_t talks = 0;        // conversations so far
};

inline constexpr std::uint32_t kAcquaintances = 16;
inline constexpr std::int32_t kEnemies = -50; // below, they do not speak to each other

class Relations {
public:
    explicit Relations(std::uint32_t inhabitants) : slots_(std::size_t{inhabitants} * kAcquaintances), count_(inhabitants, 0) {}

    std::span<const Acquaintance> of(std::uint32_t id) const { return {&slots_[std::size_t{id} * kAcquaintances], count_[id]}; }
    const Acquaintance* find(std::uint32_t id, std::uint32_t who) const {
        for (const Acquaintance& a : of(id))
            if (a.who == who) return &a;
        return nullptr;
    }
    // The entry of `who`, added with this affinity if they had not met. With no room left, the one who matters least (neither liked
    // nor disliked, then not seen for longest) is forgotten. Stays valid until the next call for the same `id`.
    Acquaintance& meet(std::uint32_t id, std::uint32_t who, std::int32_t affinity) {
        Acquaintance* const first = &slots_[std::size_t{id} * kAcquaintances];
        for (std::uint32_t k = 0; k < count_[id]; ++k)
            if (first[k].who == who) return first[k];
        Acquaintance* at = first + count_[id];
        if (count_[id] < kAcquaintances) {
            ++count_[id];
        } else {
            const auto seen = [](const Acquaintance& a) { return a.lastTalk == kNone ? 0u : a.lastTalk + 1; };
            at = std::min_element(first, first + kAcquaintances, [&](const Acquaintance& a, const Acquaintance& b) {
                const int la = std::abs(a.affinity), lb = std::abs(b.affinity);
                return la != lb ? la < lb : seen(a) < seen(b);
            });
        }
        *at = {who, kNone, static_cast<std::int16_t>(affinity), 0};
        return *at;
    }
    void like(std::uint32_t id, std::uint32_t who, std::int32_t change) {
        Acquaintance* const first = &slots_[std::size_t{id} * kAcquaintances];
        for (std::uint32_t k = 0; k < count_[id]; ++k)
            if (first[k].who == who) first[k].affinity = static_cast<std::int16_t>(std::clamp(first[k].affinity + change, -100, 100));
    }

private:
    std::vector<Acquaintance> slots_;
    std::vector<std::uint8_t> count_;
};

} // namespace throng::village
