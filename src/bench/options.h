#pragma once

#include "core/scenario.h"
#include "sim/simulation.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// Command line of the `throng` executable, shared by the headless bench and the viewer.

namespace throng {

struct Options {
    bool headless = false;
    bool help = false;

    std::string impl = "naive";
    ScenarioConfig scenario;
    RunOptions run;
    RunOptions runB;                 // options of the second version in --compare-with and --interleave

    // Headless bench.
    std::uint32_t ticks = 600;       // measured ticks
    std::uint32_t warmup = 120;      // ticks run before measuring, not recorded
    std::uint32_t overlapEvery = 0;  // count overlaps every K measured ticks; 0 = never
    float nearRadius = 40.0f;        // m; overlaps are also counted within this distance of the middle of the world
    std::string tilesCsv;            // mean agents per tile of 10 m, on the ticks of overlapEvery (empty = not written)
    std::uint32_t hashEvery = 0;     // fingerprint every K measured ticks; 0 = final state only
    std::string ticksCsv;            // one row per measured tick (empty = not written)
    std::string threadTraceCsv;      // one row per tick, phase and thread (empty = not traced)
    std::string summaryCsv;          // one row per run, appended (empty = not written)
    std::string label;               // free text copied into the summary row
    std::string compareWith;         // run `impl` and this one in lock-step, report the first divergence
    bool phases = false;             // profile: time each phase of a tick (soa only)
    std::string interleaveWith;      // A/B timing: run `impl` and this one on the same scenario, ticks alternating
    std::string navBench;            // step 5: cost of single path requests (astar, hpa, flow), no agents
    std::uint32_t requests = 200;    // requests measured by --nav-bench (--warmup requests before them)
    std::uint32_t hpaCluster = 16;   // cluster side for --nav-bench hpa

    bool sceneReport = false;        // step 6: metrics of --scene
    std::string positionsCsv;        // --scene-report: positions of the agents still in the scene (empty = not written)
    std::uint32_t positionsEvery = 8; // every K ticks
    std::string framesBin;            // city: map, then the position of every agent every positionsEvery measured ticks

    bool villageReport = false;       // track B1: metrics of a village-commute version
    bool villageCost = false;         // track B1: tick times of a day, hour by hour
    bool talkReport = false;          // track B3: a day of conversations, checked line by line
    bool talk = false;                // track B3: people talk too, with --village-cost or in the viewer
    std::string talkControl;          // "", omniscient or plant: what the checker must find
    std::string talkPicker = "scan";  // scan, sorted or bits: they must give the same day
    std::uint32_t talkEvents = 0;     // --talk-report: events per day; 0: one for 20 people
    std::uint32_t talkSlips = 0;      // track B4: tellings out of 1,000 with a wrong detail
    std::uint32_t talkDays = 1;       // --talk-report: days, from 6:00
    // Track B5: villages that trade, --trade-villages of --agents people each.
    bool tradeReport = false;                    // --trade-days of it, everything counted every hour; --ticks-csv gets the prices of each day
    bool tradeCost = false;                      // time of --ticks minutes, after ten days
    std::uint32_t tradeVillages = 10, tradeDays = 100, tradeCaravans = 60, tradeChangers = 150;
    std::uint32_t tradeShock = 0;                // the grain of village 0 gives half as much for ten days, after this day; 0: never
    bool tradeFixed = false, tradeForge = false; // controls: prices that do not move; a coin from nowhere on day 5
    bool tradeLived = false;                     // hours of work and meals of simulated villages that nobody watches
    // Track C5: passers-by, a stroll- version, for --ticks ticks after --warmup; --ticks-csv: where people were, in squares of 6 m.
    bool strollReport = false;
    std::uint32_t strollDraw = 0; // other trips in the same city
    std::uint32_t pace = 0;       // ticks per second, as in a game; 0: one after the other
    // Track B2: who sees a thief or hears a shout, for --ticks ticks from noon.
    bool senseReport = false, senseCost = false; // every budget and order against the truth; time of one of them
    std::uint32_t senseThieves = 100, senseRays = 1000;
    std::string senseOrder = "deadline";         // deadline, nearest, by id or everything
    bool senseEveryTick = false;                 // a ray again even if nobody has moved
    std::uint32_t world = 0;          // track C1: this many villages of --agents people each, and a player who goes from one to the next
    bool worldBodies = false;         // --world: bodies in every village, for comparison
    std::string worldSaves;           // track C2, --world: file to save in and to load from, at six moments of the day (empty = no saves)
    float playerSpeed = 20.0f;        // --world: m/s
    std::uint32_t awayEvery = 0;      // track C1, --village-report: watched and not watched in turn, minutes of the village
    std::string talkLog;              // --talk-report: every event, who saw it, and every time it was told (empty = not written)
    std::string transcript;           // --talk-report: some conversations, to read (empty = not written)
    bool talkBench = false;           // track B3: ns to find the line to say, by size of the rule book
    bool mindBench = false;           // track B1: ns per decision of every architecture on the same situations

    // Viewer.
    std::uint32_t startTick = 0;     // ticks simulated before the window opens
    std::uint32_t frames = 0;        // exit after this many frames; 0 = run until the window closes
    std::uint32_t select = 0xFFFFFFFF; // --talk: person selected when the window opens, for a screenshot
    std::uint32_t news = 0xFFFFFFFF;   // --talk: which of their news to ask about
    std::string screenshot;          // PNG written on the last frame (requires --frames)
};

struct ParseResult {
    bool ok = false;
    std::string error;
    Options options;
};

ParseResult parseOptions(std::span<const std::string_view> args);
std::string usage();

} // namespace throng
