#include "sim/nav/city.h"

#include "core/rng.h"
#include "sim/common/steering.h"

#include <cmath>

namespace throng::city {

namespace {

// Streams per block, added to steer::kCityBase.
constexpr std::uint32_t kKind = 0;       // square or building
constexpr std::uint32_t kDoorMask = 1;   // which sides get a door
constexpr std::uint32_t kDoorPos = 2;    // + side (0..3): position of the door along that side
constexpr std::uint32_t kSplitAxis = 10; // inner wall vertical or horizontal
constexpr std::uint32_t kSplitPos = 11;  // position of the inner wall
constexpr std::uint32_t kSplitDoor = 12; // position of its door

std::uint32_t pick(std::uint64_t seed, std::uint32_t block, std::uint32_t stream, std::uint32_t lo, std::uint32_t hi) {
    // Uniform integer in [lo, hi], from the top bits (no modulo bias worth speaking of at these ranges).
    const std::uint64_t r = rng::bits(seed, block, 0, steer::kCityBase + stream) >> 32;
    return lo + static_cast<std::uint32_t>((r * (hi - lo + 1)) >> 32);
}

void fill(NavGrid& g, std::uint32_t x0, std::uint32_t y0, std::uint32_t w, std::uint32_t h, std::uint8_t v) {
    for (std::uint32_t y = y0; y < y0 + h; ++y)
        for (std::uint32_t x = x0; x < x0 + w; ++x) g.blocked[g.index(x, y)] = v;
}

void building(NavGrid& g, std::uint32_t x0, std::uint32_t y0, std::uint64_t seed, std::uint32_t block) {
    const std::uint32_t n = kBlock;
    // Wall ring.
    fill(g, x0, y0, n, 1, 1);
    fill(g, x0, y0 + n - 1, n, 1, 1);
    fill(g, x0, y0, 1, n, 1);
    fill(g, x0 + n - 1, y0, 1, n, 1);

    // Inner wall, at least 6 cells from the ring, with a door away from both ends.
    const bool vertical = pick(seed, block, kSplitAxis, 0, 1) == 1;
    const std::uint32_t at = pick(seed, block, kSplitPos, 7, n - 8);
    const std::uint32_t door = pick(seed, block, kSplitDoor, 3, n - 3 - kDoor);
    if (vertical) {
        fill(g, x0 + at, y0, 1, n, 1);
        fill(g, x0 + at, y0 + door, 1, kDoor, 0);
    } else {
        fill(g, x0, y0 + at, n, 1, 1);
        fill(g, x0 + door, y0 + at, kDoor, 1, 0);
    }

    // Doors on 1 to 3 sides (mask 1..14, never all four, never none). Each door avoids the corners and the inner
    // wall, so it always opens on a room.
    std::uint32_t mask = pick(seed, block, kDoorMask, 1, 14);
    for (std::uint32_t side = 0; side < 4; ++side) {
        if (!(mask & (1u << side))) continue;
        // Sides 0/1 run along x (bottom/top), 2/3 along y (left/right).
        const bool alongX = side < 2;
        std::uint32_t pos = pick(seed, block, kDoorPos + side, 2, n - 2 - kDoor);
        // An inner wall crossing this side: move the door off it.
        if (alongX == vertical && pos <= at && at < pos + kDoor) pos = at + 1 <= n - 2 - kDoor ? at + 1 : at - kDoor;
        if (side == 0) fill(g, x0 + pos, y0, kDoor, 1, 0);
        if (side == 1) fill(g, x0 + pos, y0 + n - 1, kDoor, 1, 0);
        if (side == 2) fill(g, x0, y0 + pos, 1, kDoor, 0);
        if (side == 3) fill(g, x0 + n - 1, y0 + pos, 1, kDoor, 0);
    }
}

// Sets the extra cost of every walkable cell that touches a wall.
void markWallClearance(NavGrid& g) {
    for (std::uint32_t y = 0; y < g.height; ++y) {
        for (std::uint32_t x = 0; x < g.width; ++x) {
            if (!g.walkable(x, y)) continue;
            bool touches = false;
            for (std::int64_t dy = -1; dy <= 1; ++dy)
                for (std::int64_t dx = -1; dx <= 1; ++dx) touches = touches || !g.walkable(x + dx, y + dy);
            g.extra[g.index(x, y)] = touches ? kWallClearanceCost : 0;
        }
    }
}

} // namespace

void shutBuildings(NavGrid& g) {
    if (g.width < kStreet + kBlock + kStreet) return;
    const std::uint32_t perAxis = (g.width - kStreet) / (kBlock + kStreet);
    for (std::uint32_t by = 0; by < perAxis; ++by) {
        for (std::uint32_t bx = 0; bx < perAxis; ++bx) {
            const std::uint32_t x0 = kStreet + bx * (kBlock + kStreet), y0 = kStreet + by * (kBlock + kStreet);
            if (!g.walkable(x0, y0)) fill(g, x0, y0, kBlock, kBlock, 1); // no wall at the corner of a square
        }
    }
    markWallClearance(g);
}

std::vector<Vec2> doorCenters(const NavGrid& g) {
    static_assert(kDoor == 2);
    std::vector<Vec2> out;
    for (std::int64_t y = 1; y + 1 < g.height; ++y) {
        for (std::int64_t x = 1; x + 1 < g.width; ++x) {
            if (!g.walkable(x, y)) continue;
            const float cx = static_cast<float>(x), cy = static_cast<float>(y);
            const bool alongX = !g.walkable(x - 1, y) && g.walkable(x + 1, y) && !g.walkable(x + 2, y);
            const bool alongY = !g.walkable(x, y - 1) && g.walkable(x, y + 1) && !g.walkable(x, y + 2);
            if (alongX && g.walkable(x, y - 1) && g.walkable(x, y + 1)) out.push_back(Vec2{cx + 1.0f, cy + 0.5f} * g.cellSize);
            if (alongY && g.walkable(x - 1, y) && g.walkable(x + 1, y)) out.push_back(Vec2{cx + 0.5f, cy + 1.0f} * g.cellSize);
        }
    }
    return out;
}

NavGrid generate(float side, std::uint64_t seed) {
    NavGrid g;
    const auto cells = static_cast<std::uint32_t>(std::ceil(side / kCellSize));
    g.reset(cells < 1 ? 1 : cells, cells < 1 ? 1 : cells, kCellSize);
    const std::uint32_t period = kBlock + kStreet;
    if (g.width < kStreet + kBlock + kStreet) { // too small for one block: open ground
        markWallClearance(g);
        return g;
    }
    const std::uint32_t perAxis = (g.width - kStreet) / period;
    for (std::uint32_t by = 0; by < perAxis; ++by) {
        for (std::uint32_t bx = 0; bx < perAxis; ++bx) {
            const std::uint32_t block = by * perAxis + bx;
            const std::uint32_t x0 = kStreet + bx * period, y0 = kStreet + by * period;
            const float kind = rng::uniform01(seed, block, 0, steer::kCityBase + kKind);
            if (kind < kSquareShare) {
                const std::uint32_t c = (kBlock - kFountain) / 2;
                fill(g, x0 + c, y0 + c, kFountain, kFountain, 1);
            } else {
                building(g, x0, y0, seed, block);
            }
        }
    }
    markWallClearance(g);
    return g;
}

} // namespace throng::city
