#include "bench/bench.h"
#include "bench/options.h"

#ifdef THRONG_HAS_VIEWER
#include "app/viewer.h"
#endif

#include <iostream>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    std::vector<std::string_view> args(argv + 1, argv + argc);
    const throng::ParseResult parsed = throng::parseOptions(args);
    if (!parsed.ok) {
        std::cerr << "error: " << parsed.error << "\n\n" << throng::usage();
        return 2;
    }
    const throng::Options& o = parsed.options;
    if (o.help) {
        std::cout << throng::usage();
        return 0;
    }

    if (o.headless) {
        if (!o.compareWith.empty()) return throng::runCompare(o, std::cout, std::cerr);
        if (o.phases) return throng::runPhases(o, std::cout, std::cerr);
        if (o.sceneReport) return throng::runSceneReport(o, std::cout, std::cerr);
        if (o.villageReport) return throng::runVillageReport(o, std::cout, std::cerr);
        if (o.world > 0) return throng::runWorld(o, std::cout, std::cerr);
        if (o.villageCost) return throng::runVillageCost(o, std::cout, std::cerr);
        if (o.mindBench) return throng::runMindBench(o, std::cout, std::cerr);
        if (o.talkReport) return throng::runTalkReport(o, std::cout, std::cerr);
        if (o.talkBench) return throng::runTalkBench(o, std::cout, std::cerr);
        if (o.tradeReport) return throng::runTradeReport(o, std::cout, std::cerr);
        if (o.tradeCost) return throng::runTradeCost(o, std::cout, std::cerr);
        if (o.strollReport) return throng::runStrollReport(o, std::cout, std::cerr);
        if (o.senseReport) return throng::runSenseReport(o, std::cout, std::cerr);
        if (o.senseCost) return throng::runSenseCost(o, std::cout, std::cerr);
        if (!o.navBench.empty()) return throng::runNavBench(o, std::cout, std::cerr);
        if (!o.interleaveWith.empty()) return throng::runInterleave(o, std::cout, std::cerr);
        return throng::runBench(o, std::cout, std::cerr);
    }

#ifdef THRONG_HAS_VIEWER
    return throng::runViewer(o);
#else
    std::cerr << "this build has no viewer (THRONG_BUILD_APP=OFF); use --headless\n";
    return 2;
#endif
}
