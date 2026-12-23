#pragma once

#include "bench/options.h"
#include "sim/village/talk.h"

namespace throng {

// The --talk-* options, for the headless reports and the viewer.
inline village::TalkOptions talkOptions(const Options& o) {
    village::TalkOptions t;
    t.picker = o.talkPicker == "bits"     ? village::PickerKind::Bits
               : o.talkPicker == "sorted" ? village::PickerKind::Sorted
                                          : village::PickerKind::Scan;
    t.eventsPerDay = o.talkEvents;
    t.slips = o.talkSlips;
    t.omniscient = o.talkControl == "omniscient";
    return t;
}

} // namespace throng
