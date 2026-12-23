#include "sim/village/talk_inspect.h"

#include <algorithm>

namespace throng::village {

std::vector<Memory> whatsNew(const Talk& talk, std::uint32_t id) {
    const auto known = talk.memories().of(id);
    std::vector<Memory> out(known.begin(), known.end());
    std::sort(out.begin(), out.end(), [&](const Memory& a, const Memory& b) {
        const std::uint32_t ia = importance(talk.events()[a.event].kind), ib = importance(talk.events()[b.event].kind);
        return ia != ib ? ia > ib : a.learned != b.learned ? a.learned > b.learned : a.event < b.event;
    });
    return out;
}

std::string tell(const Talk& talk, std::uint32_t id, const Memory& memory, std::uint32_t tick) {
    const Event& e = talk.events()[memory.event];
    Context context{};
    const auto set = [&](Fact fact, std::uint32_t value) {
        context[static_cast<std::size_t>(fact)] = static_cast<std::uint8_t>(std::min<std::uint32_t>(value, kFactValues[static_cast<std::size_t>(fact)] - 1u));
    };
    set(Fact::Topic, static_cast<std::uint32_t>(Topic::News));
    set(Fact::EventKind, static_cast<std::uint32_t>(e.kind));
    set(Fact::EventPlace, static_cast<std::uint32_t>(e.place));
    set(Fact::Firsthand, memory.source == id);
    set(Fact::Mouths, memory.mouths);
    set(Fact::SpeakerInvolved, e.involves(id));
    set(Fact::Affinity, static_cast<std::uint32_t>(Liking::Neutral));
    const TalkBook& book = talk.book();
    const std::uint32_t rule = ScanPicker(book.rules).pick(context, memory.event); // the same words every time they are asked
    if (rule == kNoRule) return {};
    const std::uint32_t first = book.firstText[rule], count = book.firstText[rule + 1] - first;
    return fillSlots(book.texts[first + (id + memory.event) % count], {id, kNone, memory.source, &e, tick, memory.detail});
}

std::vector<ChainLink> whoToldYou(const Talk& talk, std::uint32_t id, std::uint32_t event) {
    std::vector<ChainLink> chain;
    const Memory* m = talk.memories().find(id, event);
    // Everyone learned it before telling it, so the ticks go down and nobody comes twice.
    while (m) {
        const bool saw = m->source == id;
        chain.push_back({id, m->learned, true, saw});
        if (saw) break;
        const std::uint32_t told = m->learned;
        id = m->source;
        m = talk.memories().find(id, event);
        if (!m || m->learned > told) { // forgotten since, or learned again
            chain.push_back({id, told, false, false});
            break;
        }
    }
    return chain;
}

} // namespace throng::village
