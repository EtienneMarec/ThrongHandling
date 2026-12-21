#pragma once

#include "sim/nav/nav_grid.h"

#include <cstdint>

// The small city of step 5, generated from the seed: a regular pattern of streets around blocks. A block is
// either a square (open ground with an obstacle in the middle, a fountain) or a building: a ring of wall with 1 to 3
// doors, split in two rooms by an inner wall with its own door. Every walkable cell can reach every other one:
// streets connect everything, every building has a door to the street, and the inner door joins its two rooms.
//
// Same seed and side, same city, on any machine: the only randomness comes from core/rng.h (streams
// steer::kCityBase + ..., per block).

namespace throng::city {

inline constexpr float kCellSize = 1.0f;       // m
inline constexpr std::uint32_t kStreet = 6;    // cells between blocks, and around the edge of the world
inline constexpr std::uint32_t kBlock = 30;    // cells per side of a block
inline constexpr std::uint32_t kDoor = 2;      // cells per door
inline constexpr float kSquareShare = 0.2f;    // share of blocks that are squares
inline constexpr std::uint32_t kFountain = 4;  // cells per side of the obstacle in a square

// The city on a square world of the given side (meters), with cells of kCellSize.
NavGrid generate(float side, std::uint64_t seed);

} // namespace throng::city
