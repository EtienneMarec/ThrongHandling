#include "sim/village/talk_rules.h"

#include "core/rng.h"
#include "sim/simd/avx2.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace throng::village {

namespace {

// Keeps the best rule seen: the most criteria, then the highest draw. The draws of two rules are never equal, since splitmix64
// gives different results to different numbers.
struct Best {
    std::uint32_t rule = kNoRule;
    std::uint32_t rank = 0;
    std::uint64_t draw = 0;

    void see(std::uint32_t candidate, std::uint32_t candidateRank, std::uint64_t random) {
        const std::uint64_t d = rng::splitmix64(random ^ candidate);
        if (rule != kNoRule && (candidateRank < rank || (candidateRank == rank && d < draw))) return;
        rule = candidate;
        rank = candidateRank;
        draw = d;
    }
};

// Rules by number of criteria, the most first, then in their order.
std::vector<std::uint32_t> mostCriteriaFirst(const RuleBook& book) {
    std::vector<std::uint32_t> order(book.size());
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(),
                     [&](std::uint32_t a, std::uint32_t b) { return book.criteria(a).size() > book.criteria(b).size(); });
    return order;
}

} // namespace

std::uint32_t RuleBook::add(std::span<const Criterion> criteria) {
    std::array<bool, kFacts> seen{};
    for (const Criterion& c : criteria) {
        const auto fact = static_cast<std::size_t>(c.fact);
        if (fact >= kFacts || c.lo > c.hi || c.hi >= kFactValues[fact]) throw std::invalid_argument("talk rule: criterion out of range");
        if (seen[fact]) throw std::invalid_argument("talk rule: two criteria on the same fact");
        seen[fact] = true;
    }
    criteria_.insert(criteria_.end(), criteria.begin(), criteria.end());
    first_.push_back(static_cast<std::uint32_t>(criteria_.size()));
    return size() - 1;
}

std::uint32_t ScanPicker::pick(const Context& context, std::uint64_t random) const {
    Best best;
    for (std::uint32_t rule = 0; rule < book_->size(); ++rule) {
        const auto criteria = book_->criteria(rule);
        if (std::all_of(criteria.begin(), criteria.end(), [&](const Criterion& c) { return meets(context, c); }))
            best.see(rule, static_cast<std::uint32_t>(criteria.size()), random);
    }
    return best.rule;
}

SortedPicker::SortedPicker(const RuleBook& book) {
    const std::vector<std::uint32_t> order = mostCriteriaFirst(book);
    const auto share = [](const Criterion& c) { // of the values that meet it
        return static_cast<float>(c.hi - c.lo + 1) / static_cast<float>(kFactValues[static_cast<std::size_t>(c.fact)]);
    };
    for (std::uint8_t topic = 0; topic < kFactValues[0]; ++topic) {
        for (const std::uint32_t rule : order) {
            const auto criteria = book.criteria(rule);
            const auto first = static_cast<std::uint32_t>(criteria_.size());
            bool accepts = true;
            for (const Criterion& c : criteria) {
                if (c.fact == Fact::Topic) accepts = topic >= c.lo && topic <= c.hi;
                else criteria_.push_back(c);
            }
            if (!accepts) {
                criteria_.resize(first);
                continue;
            }
            std::stable_sort(criteria_.begin() + first, criteria_.end(),
                             [&](const Criterion& a, const Criterion& b) { return share(a) < share(b); });
            entries_.push_back({rule, first, static_cast<std::uint16_t>(criteria_.size() - first), static_cast<std::uint16_t>(criteria.size())});
        }
        start_[topic + 1u] = static_cast<std::uint32_t>(entries_.size());
    }
}

std::uint32_t SortedPicker::pick(const Context& context, std::uint64_t random) const {
    Best best;
    const std::uint32_t topic = context[0];
    for (std::uint32_t i = start_[topic]; i < start_[topic + 1]; ++i) {
        const Entry& e = entries_[i];
        if (e.rank < best.rank) break;
        const Criterion* c = criteria_.data() + e.first;
        const Criterion* const end = c + e.tests;
        while (c != end && meets(context, *c)) ++c;
        if (c == end) best.see(e.rule, e.rank, random);
    }
    return best.rule;
}

BitPicker::BitPicker(const RuleBook& book) : rules_(mostCriteriaFirst(book)) {
    std::array<std::uint32_t, kFacts> uses{};
    for (const std::uint32_t rule : rules_) {
        ranks_.push_back(static_cast<std::uint32_t>(book.criteria(rule).size()));
        for (const Criterion& c : book.criteria(rule)) ++uses[static_cast<std::size_t>(c.fact)];
    }
    for (std::uint32_t fact = 0; fact < kFacts; ++fact)
        if (uses[fact] > 0) used_.push_back({fact, 0});
    std::stable_sort(used_.begin(), used_.end(), [&](const Row& a, const Row& b) { return uses[a.fact] > uses[b.fact]; });
    for (Row& row : used_) {
        row.first = rowsPerBlock_;
        rowsPerBlock_ += kFactValues[row.fact];
    }
    const std::uint32_t blocks = (book.size() + 255) / 256;
    bits_.resize(static_cast<std::size_t>(blocks) * rowsPerBlock_ * kWords);
    for (std::uint32_t at = 0; at < rules_.size(); ++at) {
        std::array<Criterion, kFacts> accepted;
        for (std::uint32_t fact = 0; fact < kFacts; ++fact)
            accepted[fact] = {static_cast<Fact>(fact), 0, static_cast<std::uint8_t>(kFactValues[fact] - 1)};
        for (const Criterion& c : book.criteria(rules_[at])) accepted[static_cast<std::size_t>(c.fact)] = c;
        for (const Row& row : used_)
            for (std::uint32_t v = accepted[row.fact].lo; v <= accepted[row.fact].hi; ++v)
                bits_[(static_cast<std::size_t>(at / 256) * rowsPerBlock_ + row.first + v) * kWords + at % 256 / 32] |= 1u << (at % 32);
    }
}

std::uint32_t BitPicker::pick(const Context& context, std::uint64_t random) const {
    Best best;
    const auto rules = static_cast<std::uint32_t>(rules_.size());
    std::array<std::uint32_t, kFacts> offsets; // of the row of each fact, in words
    const std::size_t facts = used_.size();
    for (std::size_t k = 0; k < facts; ++k) offsets[k] = (used_[k].first + context[used_[k].fact]) * kWords;

    const std::uint32_t* block = bits_.data();
    for (std::uint32_t begin = 0; begin < rules; begin += 256, block += static_cast<std::size_t>(rowsPerBlock_) * kWords) {
        if (ranks_[begin] < best.rank) break;
        const std::uint32_t here = std::min(256u, rules - begin);
        __m256i match = _mm256_set1_epi32(-1);
        std::size_t k = 0;
        for (; k + 4 <= facts; k += 4) {
            const auto row = [&](std::size_t i) { return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(block + offsets[k + i])); };
            match = _mm256_and_si256(match, _mm256_and_si256(_mm256_and_si256(row(0), row(1)), _mm256_and_si256(row(2), row(3))));
            if (_mm256_testz_si256(match, match)) break;
        }
        if (k + 4 <= facts) continue; // none left
        for (; k < facts; ++k) match = _mm256_and_si256(match, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(block + offsets[k])));

        alignas(32) std::uint32_t words[kWords];
        _mm256_store_si256(reinterpret_cast<__m256i*>(words), match);
        for (std::uint32_t w = 0; w * 32 < here; ++w) {
            std::uint32_t left = words[w];
            if (here - w * 32 < 32) left &= (1u << (here - w * 32)) - 1; // past the last rule
            for (; left != 0; left &= left - 1) {
                const std::uint32_t at = begin + w * 32 + avx2::lowestBit(left);
                if (ranks_[at] < best.rank) return best.rule;
                best.see(rules_[at], ranks_[at], random);
            }
        }
    }
    return best.rule;
}

RuleBook makeUpRules(std::uint32_t rules, std::uint64_t seed) {
    RuleBook book;
    if (rules == 0) return book;
    book.add({});
    std::vector<Criterion> criteria;
    for (std::uint32_t rule = 1; rule < rules; ++rule) {
        std::uint32_t draws = 0;
        const auto below = [&](std::uint32_t n) { return static_cast<std::uint32_t>(rng::bits(seed, rule, draws++, 0) % n); };
        criteria.clear();
        std::array<bool, kFacts> seen{};
        const auto add = [&](std::uint32_t fact) {
            seen[fact] = true;
            const std::uint32_t values = kFactValues[fact], a = below(values), b = below(5) < 3 ? a : below(values);
            criteria.push_back({static_cast<Fact>(fact), static_cast<std::uint8_t>(std::min(a, b)), static_cast<std::uint8_t>(std::max(a, b))});
        };
        const std::uint32_t wanted = 1 + below(8);
        if (below(20) != 0) add(0); // nearly every line is for a topic
        while (criteria.size() < wanted) {
            const std::uint32_t fact = 1 + std::min(below(kFacts - 1), below(kFacts - 1));
            if (!seen[fact]) add(fact);
        }
        book.add(criteria);
    }
    return book;
}

Context makeUpContext(const RuleBook& book, bool aimed, std::uint64_t seed, std::uint32_t id) {
    std::uint32_t draws = 0;
    const auto below = [&](std::uint32_t n) { return static_cast<std::uint8_t>(rng::bits(seed, id, draws++, 1) % n); };
    Context context;
    for (std::uint32_t fact = 0; fact < kFacts; ++fact) context[fact] = below(kFactValues[fact]);
    if (aimed && book.size() > 0) {
        const auto rule = static_cast<std::uint32_t>(rng::bits(seed, id, 0, 2) % book.size());
        for (const Criterion& c : book.criteria(rule))
            context[static_cast<std::size_t>(c.fact)] = static_cast<std::uint8_t>(c.lo + below(c.hi - c.lo + 1u));
    }
    return context;
}

} // namespace throng::village
