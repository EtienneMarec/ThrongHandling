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

#include <vector>

namespace throng::city {

inline constexpr float kCellSize = 1.0f;       // m
inline constexpr std::uint32_t kStreet = 6;    // cells between blocks, and around the edge of the world
inline constexpr std::uint32_t kBlock = 30;    // cells per side of a block
inline constexpr std::uint32_t kDoor = 2;      // cells per door
inline constexpr float kSquareShare = 0.2f;    // share of blocks that are squares
inline constexpr std::uint32_t kFountain = 4;  // cells per side of the obstacle in a square
// Extra cost (NavGrid::extra) of a walkable cell that touches a wall (8 neighbors, the outside counts): shortest
// paths hug the walls otherwise, every agent slides along the same line, and two opposite ones block each other.
inline constexpr std::uint8_t kWallClearanceCost = 10;

// The city on a square world of the given side (meters), with cells of kCellSize.
NavGrid generate(float side, std::uint64_t seed);

// True for a street cell of a city of `width` cells (outside every block), whatever the seed.
inline bool isStreet(std::uint32_t width, std::uint32_t x, std::uint32_t y) {
    const std::uint32_t period = kBlock + kStreet;
    if (width < kStreet + kBlock + kStreet) return true;
    const std::uint32_t end = kStreet + (width - kStreet) / period * period; // past the last block
    return x % period < kStreet || y % period < kStreet || x >= end || y >= end;
}

// Shuts the buildings of a city, for people who only pass by: streets and squares are left.
void shutBuildings(NavGrid& grid);

// Middle of every door: a gap of kDoor cells in a wall, open on both sides of the wall.
std::vector<Vec2> doorCenters(const NavGrid& grid);

} // namespace throng::city
