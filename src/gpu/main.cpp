// throng_gpu: measures the crowd on the graphics card (gpu_crowd.h), or compares its bits with the AVX2 version at every tick (--verify).

#include "core/clock.h"
#include "core/fingerprint.h"
#include "core/stats.h"
#include "gpu/gpu_crowd.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace throng;

namespace {

constexpr std::array<std::string_view, 4> kTraffic = {"none", "read", "late", "both"};
constexpr const char* kUsage = "throng_gpu [--agents N] [--seed S] [--ticks T] [--warmup W] [--traffic none|read|late|both] [--card-math] [--adapter K] [--pace HZ]\n"
                               "           [--label L] [--summary-csv PATH] [--ticks-csv PATH] [--verify] [--list]\n"
                               "  --card-math  divisions and square roots as the card does them\n"
                               "  --pace HZ    one tick every 1/HZ s, as in a game, instead of one after the other\n"
                               "  --verify     no times: the same bits as the simd version, at every tick\n";

constexpr int kNoCard = 3; // the test is skipped

struct Arguments {
    ScenarioConfig scenario;
    gpu::Options options;
    std::uint32_t ticks = 600, warmup = 120, pace = 0;
    bool verify = false, list = false;
    std::string label, summaryCsv, ticksCsv;
};

bool parse(int argc, char** argv, Arguments& a) {
    const auto number = [](std::string_view text, auto& out) {
        const auto r = std::from_chars(text.data(), text.data() + text.size(), out);
        return r.ec == std::errc{} && r.ptr == text.data() + text.size();
    };
    for (int k = 1; k < argc; ++k) {
        const std::string_view name = argv[k];
        if (name == "--verify") a.verify = true;
        else if (name == "--list") a.list = true;
        else if (name == "--card-math") a.options.sameBits = false;
        else {
            if (++k == argc) return false;
            const std::string_view value = argv[k];
            bool ok = true;
            if (name == "--agents") ok = number(value, a.scenario.agentCount) && a.scenario.agentCount > 0;
            else if (name == "--seed") ok = number(value, a.scenario.seed);
            else if (name == "--ticks") ok = number(value, a.ticks) && a.ticks > 0;
            else if (name == "--warmup") ok = number(value, a.warmup);
            else if (name == "--pace") ok = number(value, a.pace);
            else if (name == "--adapter") ok = number(value, a.options.adapter);
            else if (name == "--label") a.label = value;
            else if (name == "--summary-csv") a.summaryCsv = value;
            else if (name == "--ticks-csv") a.ticksCsv = value;
            else if (name == "--traffic") {
                const auto at = std::find(kTraffic.begin(), kTraffic.end(), value);
                ok = at != kTraffic.end();
                a.options.traffic = static_cast<gpu::Traffic>(at - kTraffic.begin());
            } else ok = false;
            if (!ok) return false;
        }
    }
    return true;
}

int verify(const Arguments& a) {
    gpu::Crowd crowd(a.scenario, a.options);
    RunOptions run;
    run.threads = 6;
    const auto reference = makeSimulation("simd", a.scenario, run);
    std::vector<AgentSnapshot> mine, theirs;
    std::uint32_t first = a.ticks;
    std::size_t different = 0;
    for (std::uint32_t t = 0; t < a.ticks; ++t) {
        crowd.step();
        reference->step();
        crowd.snapshot(mine);
        reference->snapshot(theirs);
        if (fingerprint(mine) == fingerprint(theirs)) continue;
        first = t;
        for (std::size_t k = 0; k < mine.size(); ++k) different += fingerprint({&mine[k], 1}) != fingerprint({&theirs[k], 1});
        break;
    }
    std::cout << "card,agents,seed,ticks,traffic,same_bits,first_different_tick,different_agents\n"
              << crowd.cardName() << ',' << a.scenario.agentCount << ',' << a.scenario.seed << ',' << a.ticks << ',' << kTraffic[static_cast<std::size_t>(a.options.traffic)] << ','
              << (first == a.ticks) << ',' << first << ',' << different << '\n';
    return first == a.ticks ? 0 : 1;
}

int measure(const Arguments& a) {
    using Clock = std::chrono::steady_clock;
    gpu::Crowd crowd(a.scenario, a.options);
    std::vector<std::int64_t> tick(a.ticks), card;
    auto next = Clock::now();
    for (std::uint32_t t = 0; t < a.warmup + a.ticks; ++t) {
        if (a.pace > 0) {
            next += std::chrono::nanoseconds(1'000'000'000 / a.pace);
            std::this_thread::sleep_until(next - std::chrono::milliseconds(2));
            while (Clock::now() < next) {}
        }
        const std::int64_t start = nowNs();
        crowd.step();
        const std::int64_t end = nowNs();
        // Nothing comes back: without this, commands would pile up. Late: the next tick waits by itself.
        if (a.options.traffic == gpu::Traffic::None) crowd.finish();
        for (const std::int64_t ns : crowd.takeCardTimes())
            if (t >= a.warmup && ns >= 0) card.push_back(ns);
        if (t >= a.warmup) tick[t - a.warmup] = end - start;
    }
    std::vector<AgentSnapshot> state;
    crowd.snapshot(state);
    const TickStats mine = computeStats(tick), its = computeStats(card);
    std::ostringstream row;
    row << crowd.cardName() << ',' << a.scenario.agentCount << ',' << a.scenario.seed << ',' << a.ticks << ',' << kTraffic[static_cast<std::size_t>(a.options.traffic)] << ','
        << a.options.sameBits << ',' << a.pace << ',' << a.label << ',' << mine.medianUs << ',' << mine.p99Us << ',' << mine.maxUs << ',' << its.samples << ',' << its.medianUs << ','
        << its.p99Us << ',' << its.maxUs << ',' << crowd.bytesPerTick() << ',' << std::hex << std::setw(16) << std::setfill('0') << fingerprint(state) << '\n';
    const std::string header = "card,agents,seed,ticks,traffic,same_bits_math,pace,label,tick_median_us,tick_p99_us,tick_max_us,card_samples,card_median_us,card_p99_us,card_max_us,"
                               "bytes_per_tick,final_state\n";
    std::cout << header << row.str();
    if (!a.ticksCsv.empty()) {
        std::ofstream f(a.ticksCsv);
        f << "tick,ns\n";
        for (std::size_t k = 0; k < tick.size(); ++k) f << k << ',' << tick[k] << '\n';
        if (!f) return 2;
    }
    if (!a.summaryCsv.empty()) {
        const auto parent = std::filesystem::path(a.summaryCsv).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        const bool fresh = !std::filesystem::exists(a.summaryCsv);
        std::ofstream f(a.summaryCsv, std::ios::app);
        f << (fresh ? header : "") << row.str();
        if (!f) return 2;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    Arguments a;
    if (!parse(argc, argv, a)) {
        std::cerr << kUsage;
        return 2;
    }
    try {
        const auto cards = gpu::adapters();
        if (cards.empty()) {
            std::cerr << "no graphics card\n";
            return kNoCard;
        }
        if (a.list) {
            for (const auto& card : cards) std::cout << card.name << ", " << card.ownMemory / (1024 * 1024) << " MB\n";
            return 0;
        }
        return a.verify ? verify(a) : measure(a);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 2;
    }
}
