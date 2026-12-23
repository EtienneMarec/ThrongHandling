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

// A/B timing of options.impl against options.interleaveWith: one instance of each on the same scenario, stepped
// in turn (A, B, A, B, ...), so both see the same machine conditions; a background load slows both alike, and
// the ratio of their times holds better than either time alone. Reports the median and p99 of each, and the
// median of the per-pair ratio B/A. Also checks that both end with the same fingerprint. Returns 0 on success,
// 1 if the final fingerprints differ, 2 on a setup error.
// Step 5: times single path requests on the scenario's city (--nav-bench astar|hpa|flow, --requests R).
int runNavBench(const Options& options, std::ostream& out, std::ostream& err);

// Step 6: runs a scene until every agent has left or for --ticks, and reports overlaps, door flow, stuck agents,
// travel times and the cost per agent (--scene NAME --scene-report). Returns 0 on success, 2 on a setup error.
int runSceneReport(const Options& options, std::ostream& out, std::ostream& err);

// Track B1: runs a village version and reports it (--village-report). village-commute versions, until everyone has arrived
// or for --ticks: trips, crowding, time spent stuck. The others, for a day: needs, work, conflicts, time lost. Returns 0 on success, 2 on a setup error.
int runVillageReport(const Options& options, std::ostream& out, std::ostream& err);

// Track B1: what the decisions cost. runVillageCost times the ticks of a day and the share of the decisions in them
// (--village-cost); runMindBench gives the same recorded situations to every architecture (--mind-bench). Returns 0 on
// success, 2 on a setup error.
int runVillageCost(const Options& options, std::ostream& out, std::ostream& err);
// Track C1: several villages, of which only the one around the player has bodies (sim/village/world.h).
int runWorld(const Options& options, std::ostream& out, std::ostream& err);
int runMindBench(const Options& options, std::ostream& out, std::ostream& err);

// Track B3: finds lines in made-up rule books of several sizes, with every picker (--talk-bench), caches warm and cold. Returns 0 on
// success, 1 if the pickers disagree, 2 on a setup error.
int runTalkBench(const Options& options, std::ostream& out, std::ostream& err);

// Track B3: a day of the village with conversations, every line checked by a TalkChecker (--talk-report). Lines that nobody could say
// are counted, not refused. Returns 0 on success, 2 on a setup error.
int runTalkReport(const Options& options, std::ostream& out, std::ostream& err);

// Track B5: villages that trade (sim/village/economy.h). runTradeReport lives --trade-days and adds everything up every hour
// (--trade-report); runTradeCost times --ticks steps (--trade-cost). Return 0 on success, 1 if something comes from nowhere, 2 on a setup error.
int runTradeReport(const Options& options, std::ostream& out, std::ostream& err);
int runTradeCost(const Options& options, std::ostream& out, std::ostream& err);

// Track C5: how passers-by know where to go (sim/city/stroll_sim.h). Returns 0 on success, 2 on a setup error.
int runStrollReport(const Options& options, std::ostream& out, std::ostream& err);

// Track B2: who sees thieves and hears shouts (sim/village/perception.h). runSenseReport compares every budget of rays with the truth
// (--sense-report); runSenseCost times one (--sense-cost). Return 0 on success, 2 on a setup error.
int runSenseReport(const Options& options, std::ostream& out, std::ostream& err);
int runSenseCost(const Options& options, std::ostream& out, std::ostream& err);

int runInterleave(const Options& options, std::ostream& out, std::ostream& err);

} // namespace throng
