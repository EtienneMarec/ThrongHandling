#include "bench/options.h"

#include <doctest/doctest.h>

#include <vector>

using namespace throng;

namespace {

ParseResult parse(std::vector<std::string_view> args) { return parseOptions(args); }

} // namespace

TEST_CASE("headless options are parsed") {
    const ParseResult r = parse({"--headless", "--impl", "drift", "--agents", "5000", "--ticks", "300", "--seed",
                                 "9", "--threads", "1", "--summary-csv", "out/s.csv"});
    REQUIRE(r.ok);
    CHECK(r.options.headless);
    CHECK(r.options.impl == "drift");
    CHECK(r.options.scenario.agentCount == 5000);
    CHECK(r.options.ticks == 300);
    CHECK(r.options.scenario.seed == 9);
    CHECK(r.options.summaryCsv == "out/s.csv");
}

TEST_CASE("bad options are rejected with a message") {
    CHECK_FALSE(parse({"--agents"}).ok);
    CHECK_FALSE(parse({"--agents", "12x"}).ok);
    CHECK_FALSE(parse({"--agents", "0"}).ok);
    CHECK_FALSE(parse({"--frobnicate"}).ok);
    CHECK_FALSE(parse({"--screenshot", "a.png"}).ok);
    CHECK_FALSE(parse({"--density", "-1"}).ok);
    CHECK_FALSE(parse({"--headless", "--positions-csv", "a.csv"}).ok); // --scene-report only
    CHECK_FALSE(parse({"--positions-every", "0"}).ok);
    CHECK_FALSE(parse({"--headless", "--impl", "naive", "--frames-bin", "a.bin"}).ok); // a city only
    CHECK(parse({"--headless", "--impl", "city-flow", "--frames-bin", "a.bin"}).options.framesBin == "a.bin");
    CHECK(parse({"--headless", "--impl", "village-fsm", "--village-report", "--frames-bin", "a.bin"}).ok);
    CHECK_FALSE(parse({"--headless", "--impl", "village-fsm", "--frames-bin", "a.bin"}).ok);
    CHECK(parse({"--headless", "--talk-bench"}).options.talkBench);
    CHECK(parse({"--headless", "--talk-report", "--talk-control", "plant", "--talk-picker", "bits"}).ok);
    CHECK_FALSE(parse({"--headless", "--talk-report", "--talk-control", "none"}).ok);
    CHECK(parse({"--headless", "--talk-report", "--talk-slips", "50", "--talk-days", "3"}).ok);
    CHECK_FALSE(parse({"--headless", "--talk-report", "--talk-days", "0"}).ok);
    CHECK(parse({"--headless", "--impl", "village-utility", "--world", "10", "--player-speed", "20", "--away-decisions", "120"}).ok);
    CHECK_FALSE(parse({"--impl", "village-utility", "--world", "10"}).ok);
    CHECK_FALSE(parse({"--headless", "--impl", "grid", "--away"}).ok);
    CHECK_FALSE(parse({"--headless", "--impl", "village-utility", "--away-every", "120"}).ok);
    CHECK_FALSE(parse({"--headless", "--talk-report", "--talk-picker", "best"}).ok);
    CHECK(parse({"--headless", "--impl", "village-utility", "--village-cost", "--talk"}).options.talk);
    CHECK(parse({"--impl", "village-utility", "--talk"}).ok);
    CHECK_FALSE(parse({"--impl", "city-flow", "--talk"}).ok);
    CHECK_FALSE(parse({"--headless", "--impl", "village-utility", "--village-report", "--talk"}).ok);
    CHECK(parse({"--headless", "--scene-report", "--positions-csv", "a.csv"}).options.positionsCsv == "a.csv");
    CHECK(parse({"--frames", "10", "--screenshot", "a.png"}).ok);
    CHECK(parse({"--start-tick", "600"}).options.startTick == 600);
}
