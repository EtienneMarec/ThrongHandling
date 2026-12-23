#pragma once

#include "sim/village/talk.h"

#include <cstdint>
#include <string>
#include <vector>

// Track B3: the two questions a player can ask to anyone: "what's new?" and "who told you?". Reading only, from the memories alone.

namespace throng::village {

// What this person remembers, what matters most first, then what they learned last.
std::vector<Memory> whatsNew(const Talk& talk, std::uint32_t id);

// How they would tell it to somebody they do not know, in the words of the rule book.
std::string tell(const Talk& talk, std::uint32_t id, const Memory& memory, std::uint32_t tick);

struct ChainLink {
    std::uint32_t id = kNone;
    std::uint32_t learned = 0; // tick; when they told the next one, if they have forgotten
    bool remembers = true;     // false: they told it, and have forgotten where they had it from. Nobody can go further back
    bool saw = false;          // a witness: the end of the chain
};
// From this person back to a witness, mouth by mouth. Empty if they do not know of the event.
std::vector<ChainLink> whoToldYou(const Talk& talk, std::uint32_t id, std::uint32_t event);

} // namespace throng::village
