#pragma once

#include "bench/options.h"

#include <iosfwd>

namespace throng {

// Headless run: times step() only, writes the CSV files, prints a one-line summary.
// Returns 0 on success, 2 on a setup error.
int runBench(const Options& options, std::ostream& out, std::ostream& err);

// Runs options.impl and options.compareWith in lock-step and compares their canonical state at
// every tick. Returns 0 if identical, 1 at the first divergence, 2 on a setup error.
int runCompare(const Options& options, std::ostream& out, std::ostream& err);

// Profile of the soa version: alternates fused ticks (step) and phase-split ticks (stepPhased), and reports the
// median time of each phase, plus two probes (wander draws; distance tests without keeping terms). Returns 0 on success, 2 on a setup error.
int runPhases(const Options& options, std::ostream& out, std::ostream& err);

} // namespace throng
