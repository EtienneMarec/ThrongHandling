#pragma once

#include "core/vec2.h"

#include <cstdint>
#include <vector>

// Separation sum in ascending id order, for versions that find neighbors in another order (grid, SoA).
// The naive version adds terms while walking ids 0..n-1; adding the same terms in the same order gives the same
// bits, so these versions collect (id, term) pairs, sort them by id, then add them one by one.

namespace throng {

struct NeighborTerm {
    std::uint32_t id;
    Vec2 term;
};

// Sorts `terms` by id (insertion sort: about 3 terms per agent at the reference density) and returns their sum.
inline Vec2 sumInIdOrder(std::vector<NeighborTerm>& terms) {
    for (std::size_t i = 1; i < terms.size(); ++i) {
        const NeighborTerm key = terms[i];
        std::size_t k = i;
        for (; k > 0 && terms[k - 1].id > key.id; --k) terms[k] = terms[k - 1];
        terms[k] = key;
    }
    Vec2 sum{0.0f, 0.0f};
    for (const NeighborTerm& t : terms) sum = sum + t.term;
    return sum;
}

} // namespace throng
