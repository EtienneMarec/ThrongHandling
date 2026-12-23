#include "bench/options.h"

#include <charconv>

namespace throng {

namespace {

template <typename T>
bool parseNumber(std::string_view text, T& out) {
    const char* first = text.data();
    const char* last = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(first, last, out);
    return ec == std::errc() && ptr == last;
}

} // namespace

std::string usage() {
    return "usage: throng [--headless] [options]\n"
           "\n"
           "Scenario:\n"
           "  --impl NAME           simulation version: drift, naive, grid, soa, simd, city-astar,\n"
           "                        city-hpa, city-flow, city-astar-simd, city-hpa-simd,\n"
           "                        city-flow-simd, city-flow-orca, city-flow-orca-simd,\n"
           "                        city-flow-mixed, city-flow-mixed-simd,\n"
           "                        avoid-separation, avoid-orca, avoid-rvo,\n"
           "                        village-commute, village-commute-both, village-random, village-fsm,\n"
           "                        village-bt, village-utility (default naive)\n"
           "  --agents N            agent count (default 1000)\n"
           "  --seed S              scenario seed (default 1)\n"
           "  --density D           agents per square meter (default 0.25)\n"
           "  --threads K           worker threads (default 1)\n"
           "  --destinations D      step 5: shared destinations (default 10)\n"
           "  --path-budget N       step 5: path work per tick, node expansions or settled cells (default 20000)\n"
           "  --crowd-routes        step 6d: city-flow-* versions, routes that avoid the crowd\n"
           "  --scene S             step 6: crossing, door, door-both-ways, door-lanes,\n"
           "                        door-turns or circle (avoid-* versions)\n"
           "  --scene-report        step 6: run --scene to its end (at most --ticks) and report its metrics\n"
           "  --lod-near D          step 7: agents farther than D meters from the middle of the world decide every 4\n"
           "  --lod-middle D        ticks, farther than this one every 16, farther than --lod-far without looking at the\n"
           "  --lod-far D           others (city-flow-orca versions; default: all of them every tick)\n"
           "  --village-report      track B1: run a village-commute version until everyone has arrived (at most --ticks),\n"
           "                        or another village version from 4:00 to 6:00 of the next day\n"
           "  --same-hours          track B1: everyone starts work at 8:00, instead of between 7:00 and 9:00\n"
           "  --village-cost        track B1: time every tick of a village version from 6:00, for --ticks (a day: 172800);\n"
           "                        one summary row per hour, then one for all of them\n"
           "  --mind-bench          track B1: time each architecture on the situations met by --impl at 8 hours of the day,\n"
           "                        as far as --ticks goes, from 6:00 too\n"
           "  --talk-bench          track B3: time the three ways to find the line to say among 100 to 10,000 made-up rules\n"
           "  --talk-report         track B3: the day of a village version with conversations, from 4:00 to 6:00 of the next day, every\n"
           "                        line checked: does the speaker know it?\n"
           "  --talk                track B3: with --village-cost or in the viewer, people talk too. In the viewer, click on someone to\n"
           "                        see what they know\n"
           "  --select ID, --news K with --talk in the viewer: start with this person selected, asked about their K-th news\n"
           "  --talk-control C      with it: omniscient (everyone knows everything), plant (one false memory, at 18:00) or\n"
           "                        twist (someone believes a wrong detail that nobody told them): the\n"
           "                        checker must object\n"
           "  --talk-picker P       with it: scan, sorted or bits (default scan)\n"
           "  --talk-events E       with it: events per day (default: one for 20 people)\n"
           "  --talk-slips S        track B4: S times out of 1,000, someone who tells something gets a detail wrong (default 0)\n"
           "  --talk-days D         with --talk-report: D days instead of one\n"
           "  --transcript PATH     with it: write a sample of the conversations\n"
           "  --talk-log PATH       with it: write every event, who saw it, and every time it was told (CSV)\n"
           "  --positions-csv PATH  with --scene-report: write where each agent still in the scene is, for the video\n"
           "  --frames-bin PATH     city versions: write the map, then where every agent is, for the video (binary)\n"
           "                        with --village-report or --talk-report: what everyone is doing too, from 6:00\n"
           "  --away                track C1, village versions: nobody watches, trips are hours of arrival\n"
           "  --away-decisions K    away, people decide every K ticks (default 30)\n"
           "  --away-every M        with --village-report: watched and not watched in turn, every M minutes of the village\n"
           "  --world N             track C1: N villages of --agents people, a player who goes from one to the next; times of\n"
           "                        --ticks ticks after 6:00\n"
           "  --world-bodies        with --world: bodies in every village, with the levels of detail, for comparison\n"
           "  --world-saves FILE    track C2, with --world: the day is saved in FILE at six moments, and each time a new\n"
           "                        world goes on from there to the end; same bits, sizes and times\n"
           "  --player-speed V      with --world: m/s (default 20)\n"
           "  --stroll-report       track C5: a stroll- version (astar, groups, followers, streets, fields, cache, hops,\n"
           "                        mixed, one-place): searches, trips, groups, times; --ticks-csv: where people were\n"
           "  --stroll-draw D       other trips in the same city (default 0)\n"
           "  --pace HZ             start HZ ticks per second, as in a game (default 0: one after the other)\n"
           "  --sense-report        track B2: who sees thieves and hears shouts from noon, for --ticks ticks, with several\n"
           "                        budgets of rays, against the truth\n"
           "  --sense-cost          track B2: its times, with --sense-thieves (100), --sense-rays per tick (1000) and\n"
           "                        --sense-order (deadline, nearest, \"by id\" or everything); --sense-every-tick: a ray again even if\n"
           "                        nobody has moved since the last one ended in a wall\n"
           "  --trade-report        track B5: villages of --agents people that trade; everything counted every hour;\n"
           "                        --ticks-csv gets the prices of each day\n"
           "  --trade-cost          track B5: times of --ticks minutes of it, after ten days\n"
           "  --trade-villages V, --trade-days D, --trade-caravans C (per village), --trade-changers P (people out of\n"
           "                        1,000 who think of another trade each day): defaults 10, 100, 60, 150\n"
           "  --trade-shock D       the grain of village 0 gives half as much for ten days after day D\n"
           "  --trade-lived         with --trade-report: hours of work and meals of simulated villages\n"
           "  --trade-fixed, --trade-forge   controls: prices that do not move; a coin from nowhere on day 5\n"
           "  --positions-every K   both: every K ticks (default 8)\n"
           "  --nav-bench M         step 5: time single path requests, M = astar, hpa or flow (no agents;\n"
           "                        --warmup requests first, then --requests R, default 200)\n"
           "  --hpa-cluster C       cluster side for --nav-bench hpa (default 16)\n"
           "  --threads-b K         worker threads of the --compare-with or --interleave version (default 1)\n"
           "\n"
           "Headless bench (--headless):\n"
           "  --ticks T             measured ticks (default 600)\n"
           "  --warmup W            unrecorded ticks before measuring (default 120)\n"
           "  --overlap-every K     count overlapping agents (disks of radius 0.25 m) every K ticks, untimed (default 0: never)\n"
           "  --near-radius R       count them again within R meters of the middle of the world (default 40)\n"
           "  --tiles-csv PATH      with --overlap-every: write the mean number of agents per tile of 10 m\n"
           "  --hash-every K        fingerprint every K ticks; 0 = final state only (default 0)\n"
           "  --ticks-csv PATH      write one row per measured tick\n"
           "  --thread-trace PATH   diagnosis: write one row per tick, phase and thread (simd, --threads > 1)\n"
           "  --summary-csv PATH    append one summary row (median, p95, p99, max)\n"
           "  --label TEXT          free text copied into the summary row\n"
           "  --compare-with NAME   run --impl and NAME in lock-step, report the first divergence\n"
           "  --phases              profile: time each phase of a tick (soa only); --summary-csv gets one row per phase\n"
           "  --interleave NAME     A/B timing: run --impl and NAME on the same scenario, one tick each in turn\n"
           "\n"
           "Viewer (default):\n"
           "  --start-tick T        simulate T ticks before opening the window\n"
           "  --frames N            exit after N frames\n"
           "  --screenshot PATH     save a PNG of the last frame (requires --frames)\n";
}

ParseResult parseOptions(std::span<const std::string_view> args) {
    ParseResult r;
    Options& o = r.options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        auto value = [&](std::string_view& out) {
            if (i + 1 >= args.size()) {
                r.error = std::string("missing value after ") + std::string(a);
                return false;
            }
            out = args[++i];
            return true;
        };
        auto number = [&](auto& out) {
            std::string_view v;
            if (!value(v)) return false;
            if (!parseNumber(v, out)) {
                r.error = std::string("invalid number for ") + std::string(a) + ": " + std::string(v);
                return false;
            }
            return true;
        };
        auto text = [&](std::string& out) {
            std::string_view v;
            if (!value(v)) return false;
            out = std::string(v);
            return true;
        };

        bool ok = true;
        if (a == "--headless") o.headless = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--impl") ok = text(o.impl);
        else if (a == "--agents") ok = number(o.scenario.agentCount);
        else if (a == "--seed") ok = number(o.scenario.seed);
        else if (a == "--density") ok = number(o.scenario.density);
        else if (a == "--threads") ok = number(o.run.threads);
        else if (a == "--threads-b") ok = number(o.runB.threads);
        else if (a == "--destinations") ok = number(o.scenario.destinations);
        else if (a == "--scene") {
            std::string scene;
            ok = text(scene);
            for (const SceneKind k : {SceneKind::Crossing, SceneKind::Door, SceneKind::DoorBothWays,
                                      SceneKind::DoorLanes, SceneKind::DoorTurns, SceneKind::Circle}) {
                if (scene == sceneName(k)) o.scenario.scene = k;
            }
            if (ok && o.scenario.scene == SceneKind::None) {
                r.error = "unknown scene: " + scene;
                ok = false;
            }
        }
        else if (a == "--scene-report") o.sceneReport = true;
        else if (a == "--village-report") o.villageReport = true;
        else if (a == "--same-hours") o.scenario.sameHours = true;
        else if (a == "--village-cost") o.villageCost = true;
        else if (a == "--mind-bench") o.mindBench = true;
        else if (a == "--talk-bench") o.talkBench = true;
        else if (a == "--talk-report") o.talkReport = true;
        else if (a == "--talk") o.talk = true;
        else if (a == "--select") ok = number(o.select);
        else if (a == "--news") ok = number(o.news);
        else if (a == "--talk-control") ok = text(o.talkControl);
        else if (a == "--talk-picker") ok = text(o.talkPicker);
        else if (a == "--talk-slips") ok = number(o.talkSlips);
        else if (a == "--talk-days") ok = number(o.talkDays);
        else if (a == "--talk-log") ok = text(o.talkLog);
        else if (a == "--talk-events") ok = number(o.talkEvents);
        else if (a == "--transcript") ok = text(o.transcript);
        else if (a == "--lod-near") ok = number(o.run.lod.near);
        else if (a == "--lod-middle") ok = number(o.run.lod.middle);
        else if (a == "--lod-far") ok = number(o.run.lod.far);
        else if (a == "--near-radius") ok = number(o.nearRadius);
        else if (a == "--tiles-csv") ok = text(o.tilesCsv);
        else if (a == "--positions-csv") ok = text(o.positionsCsv);
        else if (a == "--frames-bin") ok = text(o.framesBin);
        else if (a == "--trade-report") o.tradeReport = true;
        else if (a == "--trade-cost") o.tradeCost = true;
        else if (a == "--trade-villages") ok = number(o.tradeVillages);
        else if (a == "--trade-days") ok = number(o.tradeDays);
        else if (a == "--trade-caravans") ok = number(o.tradeCaravans);
        else if (a == "--trade-changers") ok = number(o.tradeChangers);
        else if (a == "--trade-shock") ok = number(o.tradeShock);
        else if (a == "--trade-fixed") o.tradeFixed = true;
        else if (a == "--trade-forge") o.tradeForge = true;
        else if (a == "--trade-lived") o.tradeLived = true;
        else if (a == "--stroll-report") o.strollReport = true;
        else if (a == "--stroll-draw") ok = number(o.strollDraw);
        else if (a == "--pace") ok = number(o.pace) && o.pace <= 1000;
        else if (a == "--sense-report") o.senseReport = true;
        else if (a == "--sense-cost") o.senseCost = true;
        else if (a == "--sense-thieves") ok = number(o.senseThieves);
        else if (a == "--sense-rays") ok = number(o.senseRays);
        else if (a == "--sense-every-tick") o.senseEveryTick = true;
        else if (a == "--sense-order") ok = text(o.senseOrder);
        else if (a == "--world") ok = number(o.world);
        else if (a == "--world-bodies") o.worldBodies = true;
        else if (a == "--world-saves") ok = text(o.worldSaves);
        else if (a == "--player-speed") ok = number(o.playerSpeed);
        else if (a == "--away") o.run.away = true;
        else if (a == "--away-decisions") ok = number(o.run.awayDecisionTicks);
        else if (a == "--away-every") ok = number(o.awayEvery);
        else if (a == "--positions-every") ok = number(o.positionsEvery);
        else if (a == "--crowd-routes") o.run.crowdRoutes = true;
        else if (a == "--path-budget") ok = number(o.run.pathBudget);
        else if (a == "--nav-bench") ok = text(o.navBench);
        else if (a == "--requests") ok = number(o.requests);
        else if (a == "--hpa-cluster") ok = number(o.hpaCluster);
        else if (a == "--ticks") ok = number(o.ticks);
        else if (a == "--warmup") ok = number(o.warmup);
        else if (a == "--overlap-every") ok = number(o.overlapEvery);
        else if (a == "--hash-every") ok = number(o.hashEvery);
        else if (a == "--ticks-csv") ok = text(o.ticksCsv);
        else if (a == "--thread-trace") ok = text(o.threadTraceCsv);
        else if (a == "--summary-csv") ok = text(o.summaryCsv);
        else if (a == "--label") ok = text(o.label);
        else if (a == "--compare-with") ok = text(o.compareWith);
        else if (a == "--phases") o.phases = true;
        else if (a == "--interleave") ok = text(o.interleaveWith);
        else if (a == "--start-tick") ok = number(o.startTick);
        else if (a == "--frames") ok = number(o.frames);
        else if (a == "--screenshot") ok = text(o.screenshot);
        else {
            r.error = std::string("unknown option: ") + std::string(a);
            ok = false;
        }
        if (!ok) return r;
    }

    o.runB.crowdRoutes = o.run.crowdRoutes;
    o.runB.lod = o.run.lod;
    o.runB.pathBudget = o.run.pathBudget; // the compared version gets the same path budget
    if (o.scenario.agentCount == 0) r.error = "--agents must be at least 1";
    else if (!(o.scenario.density > 0.0f)) r.error = "--density must be positive";
    else if (o.scenario.destinations == 0) r.error = "--destinations must be at least 1";
    else if (o.run.threads == 0 || o.runB.threads == 0) r.error = "--threads and --threads-b must be at least 1";
    else if (o.headless && o.ticks == 0) r.error = "--ticks must be at least 1";
    else if (!o.screenshot.empty() && o.frames == 0) r.error = "--screenshot requires --frames";
    else if (!o.positionsCsv.empty() && !(o.headless && o.sceneReport))
        r.error = "--positions-csv requires --headless --scene-report";
    else if (!(o.run.lod.near <= o.run.lod.middle && o.run.lod.middle <= o.run.lod.far))
        r.error = "--lod-near, --lod-middle and --lod-far must be in this order";
    else if (!o.tilesCsv.empty() && o.overlapEvery == 0) r.error = "--tiles-csv requires --overlap-every";
    else if (!o.framesBin.empty() && !(o.headless && !o.sceneReport &&
                                       (o.impl.substr(0, 5) == "city-" || o.strollReport || ((o.villageReport || o.talkReport) && o.impl.substr(0, 8) == "village-"))))
        r.error = "--frames-bin requires --headless and a city version, --stroll-report, or a village version with --village-report or --talk-report";
    else if (!o.talkControl.empty() && o.talkControl != "omniscient" && o.talkControl != "plant" && o.talkControl != "twist")
        r.error = "--talk-control must be omniscient, plant or twist";
    else if (o.talkSlips > 1000 || o.talkDays == 0 || o.talkDays > 30) r.error = "--talk-slips goes up to 1000, --talk-days from 1 to 30";
    else if (o.talk && (o.impl.substr(0, 8) != "village-" || (o.headless && !o.villageCost)))
        r.error = "--talk requires a village version, in the viewer or with --headless --village-cost";
    else if (o.select != 0xFFFFFFFF && (!o.talk || o.headless || o.select >= o.scenario.agentCount)) r.error = "--select requires --talk, the viewer and somebody";
    else if (o.talkPicker != "scan" && o.talkPicker != "sorted" && o.talkPicker != "bits")
        r.error = "--talk-picker must be scan, sorted or bits";
    else if (o.run.awayDecisionTicks == 0) r.error = "--away-decisions must be at least 1";
    else if ((o.run.away || o.awayEvery > 0) && o.impl.substr(0, 8) != "village-") r.error = "--away and --away-every require a village version";
    else if (o.world > 0 && (!o.headless || o.impl.substr(0, 8) != "village-" || !(o.playerSpeed >= 0.0f)))
        r.error = "--world requires --headless, a village version and a speed";
    else if (o.awayEvery > 0 && !(o.headless && o.villageReport)) r.error = "--away-every requires --headless --village-report";
    else if ((o.tradeReport || o.tradeCost) && (!o.headless || o.tradeVillages == 0 || o.tradeDays == 0 || o.tradeChangers > 1000))
        r.error = "--trade-report and --trade-cost require --headless, a village, a day, and at most 1000 --trade-changers";
    else if (o.strollReport && !o.headless) r.error = "--stroll-report requires --headless";
    else if ((o.senseReport || o.senseCost) && (!o.headless || o.impl.substr(0, 8) != "village-" || o.senseThieves == 0 || o.senseThieves > 4000))
        r.error = "--sense-report and --sense-cost require --headless, a village version, and 1 to 4000 --sense-thieves";
    else if (o.senseOrder != "deadline" && o.senseOrder != "nearest" && o.senseOrder != "by id" && o.senseOrder != "everything")
        r.error = "--sense-order must be deadline, nearest, by id or everything";
    else if (o.positionsEvery == 0) r.error = "--positions-every must be at least 1";
    else if (o.hpaCluster < 2) r.error = "--hpa-cluster must be at least 2";
    r.ok = r.error.empty();
    return r;
}

} // namespace throng
