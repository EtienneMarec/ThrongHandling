#include "bench/bench.h"
#include "core/clock.h"
#include "core/rng.h"
#include "core/stats.h"
#include "sim/village/talk_rules.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <sstream>
#include <vector>

namespace throng {

int runTalkBench(const Options& o, std::ostream& out, std::ostream& err) {
    using namespace village;
    constexpr std::array kSizes = {100u, 200u, 1000u, 10000u};
    constexpr std::uint32_t kContexts = 4096; // enough for the branch predictor not to learn them by heart
    constexpr std::uint32_t kPickers = 3;
    constexpr int kRounds = 15;
    // At 30 lines per tick nothing stays in the first caches between two ticks: this many choices, then the caches are emptied.
    constexpr std::uint32_t kPerTick = 32;
    constexpr int kColdTicks = 200;

    std::vector<std::uint64_t> other(4u << 20); // 32 MB: more than the last cache
    std::uint64_t sink = 0;
    bool same = true;
    std::ostringstream rows;
    for (const std::uint32_t size : kSizes) {
        const RuleBook book = makeUpRules(size, o.scenario.seed);
        const ScanPicker scan(book);
        const SortedPicker sorted(book);
        const BitPicker bits(book);
        const std::array<const char*, kPickers> names = {"scan", "sorted", "bits"};
        const std::array<std::size_t, kPickers> bytes = {scan.bytes(), sorted.bytes(), bits.bytes()};
        for (const bool aimed : {false, true}) {
            std::vector<Context> contexts;
            std::vector<std::uint64_t> randoms;
            for (std::uint32_t id = 0; id < kContexts; ++id) {
                contexts.push_back(makeUpContext(book, aimed, o.scenario.seed, id));
                randoms.push_back(rng::bits(o.scenario.seed, id, 0, 3));
            }
            const auto pickAll = [&](std::uint32_t picker, std::uint32_t begin, std::uint32_t end) {
                std::uint64_t sum = 0;
                const auto go = [&](const auto& p) {
                    for (std::uint32_t i = begin; i < end; ++i) sum = sum * 31 + p.pick(contexts[i], randoms[i]);
                };
                if (picker == 0) go(scan);
                else if (picker == 1) go(sorted);
                else go(bits);
                return sum;
            };
            const std::uint64_t reference = pickAll(0, 0, kContexts);
            double criteria = 0;
            for (std::uint32_t i = 0; i < kContexts; ++i)
                criteria += static_cast<double>(book.criteria(scan.pick(contexts[i], randoms[i])).size()) / kContexts;

            std::array<std::vector<std::int64_t>, kPickers> warm, cold;
            for (int round = 0; round < kRounds; ++round) {
                for (std::uint32_t k = 0; k < kPickers; ++k) {
                    const std::uint32_t p = (k + static_cast<std::uint32_t>(round)) % kPickers;
                    const std::int64_t start = nowNs();
                    same = pickAll(p, 0, kContexts) == reference && same;
                    warm[p].push_back(nowNs() - start);
                }
            }
            for (int tick = 0; tick < kColdTicks; ++tick) {
                const std::uint32_t p = static_cast<std::uint32_t>(tick) % kPickers;
                const std::uint32_t begin = static_cast<std::uint32_t>(tick) * kPerTick % kContexts;
                for (std::size_t i = 0; i < other.size(); i += 8) sink += ++other[i];
                const std::int64_t start = nowNs();
                sink += pickAll(p, begin, begin + kPerTick);
                cold[p].push_back(nowNs() - start);
            }
            for (std::uint32_t p = 0; p < kPickers; ++p) {
                std::sort(warm[p].begin(), warm[p].end());
                std::sort(cold[p].begin(), cold[p].end());
                rows << size << ',' << (aimed ? "aimed" : "random") << ',' << names[p] << ',' << o.scenario.seed << ',' << o.label << ','
                     << static_cast<double>(percentileNearestRank(warm[p], 50.0)) / kContexts << ','
                     << static_cast<double>(warm[p].front()) / kContexts << ','
                     << static_cast<double>(percentileNearestRank(cold[p], 50.0)) / kPerTick << ',' << criteria << ',' << bytes[p] << '\n';
            }
        }
    }
    if (!same) {
        err << "the pickers do not agree\n";
        return 1;
    }
    const std::string header = "rules,contexts,picker,seed,label,ns_median,ns_min,ns_cold_median,criteria_mean,bytes\n";
    out << "choices " << sink << '\n' << header << rows.str(); // the sum keeps the choices from being optimized away
    if (o.summaryCsv.empty()) return 0;
    const auto parent = std::filesystem::path(o.summaryCsv).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    const bool fresh = !std::filesystem::exists(o.summaryCsv);
    std::ofstream f(o.summaryCsv, std::ios::app);
    if (!f) {
        err << "cannot write " << o.summaryCsv << '\n';
        return 2;
    }
    if (fresh) f << header;
    f << rows.str();
    return 0;
}

} // namespace throng
