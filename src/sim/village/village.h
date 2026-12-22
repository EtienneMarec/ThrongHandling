#pragma once

#include "sim/nav/nav_grid.h"

#include <cstdint>
#include <span>
#include <vector>

// Track B1: the city of sim/nav/city.h with a use for every building, and smart objects in them. An object says what it
// offers (which need, how fast, for how long, to how many people at once): whoever decides reads that, and knows nothing
// about beds or tables.
//
// Objects are not obstacles: they stand on open cells, and people walk between them.
//
// Same seed, side and number of inhabitants, same village: randomness comes only from core/rng.h (steer::kVillageBase).

namespace throng::village {

inline constexpr std::uint32_t kNone = 0xFFFFFFFFu;

enum class Role : std::uint8_t { Square, Home, Workshop, Tavern };
enum class Need : std::uint8_t { Hunger, Sleep, Social, Work, Wash };
inline constexpr std::uint32_t kNeeds = 5;
enum class ObjectKind : std::uint8_t { Bed, Workplace, Counter, Table, Bench, Washstand };
inline constexpr std::uint32_t kObjectKinds = 6;

// What a kind of object offers. Times are in minutes of the village.
struct Offer {
    Need need;
    float gainPerMinute; // the need goes from 0 (urgent) to 1 (satisfied)
    std::uint32_t minutes; // how long one use lasts
};

inline constexpr Offer kOffers[kObjectKinds] = {
    {Need::Sleep, 1.0f / 480.0f, 480}, // bed
    {Need::Work, 1.0f / 480.0f, 240},  // workplace: half a day, with a break in between
    {Need::Hunger, 1.0f / 30.0f, 30},  // counter
    {Need::Social, 1.0f / 90.0f, 60},  // table
    {Need::Social, 1.0f / 180.0f, 30}, // bench: closer, but slower
    {Need::Wash, 1.0f / 15.0f, 15},    // washstand
};
constexpr const Offer& offer(ObjectKind kind) { return kOffers[static_cast<std::uint32_t>(kind)]; }

struct SmartObject {
    std::uint32_t cell;
    std::uint32_t building;
    std::uint32_t room;
    ObjectKind kind;
    std::uint8_t places; // people who can use it at the same time
};

// A block of the city: a building, or a square.
struct Building {
    Role role;
    std::uint32_t x, y;                     // its lowest cell; city::kBlock cells per side
    std::uint32_t firstObject, objectCount; // its objects follow each other in Village::objects
};

// A part of a building between walls, doors excluded, or a whole square: cells [x, x + width) x [y, y + height).
struct Room {
    std::uint32_t building;
    std::uint32_t x, y, width, height;

    bool contains(std::uint32_t cellX, std::uint32_t cellY) const {
        return cellX - x < width && cellY - y < height; // unsigned: a cell before the room wraps around to a large number
    }
};

struct Inhabitant {
    std::uint32_t bed;       // object; as many inhabitants as places are given each bed
    std::uint32_t workplace; // object; the same
};

inline constexpr float kMaxCommute = 100.0f;            // m, from bed to workplace in a straight line
inline constexpr std::uint32_t kBuildingsPerTavern = 10;
inline constexpr std::uint32_t kCounterEvery = 8;       // one object in 8 of homes and workshops is a counter
inline constexpr std::uint32_t kWashstandEvery = 16;    // one object in 16 of homes is a washstand
// In the evening everyone wants a seat at the same time.
inline constexpr std::uint32_t kHomeTableEvery = 3;     // one object in 3 of homes is a table
inline constexpr std::uint32_t kBenchEvery = 8;         // one cell in 8 of the squares is a bench
inline constexpr std::uint32_t kCounterPlaces = 4, kTablePlaces = 4, kBenchPlaces = 2, kWashstandPlaces = 6;

struct Village {
    NavGrid grid;
    std::vector<Building> buildings;
    std::vector<Room> rooms;
    std::vector<SmartObject> objects;
    std::vector<Inhabitant> inhabitants;

    std::span<const SmartObject> objectsOf(std::uint32_t building) const {
        const Building& b = buildings[building];
        return {objects.data() + b.firstObject, b.objectCount};
    }
};

// Throws std::invalid_argument if the city has fewer than 3 buildings (a home, a workshop, a tavern), or if a bed or a
// workplace would need more than 255 places.
Village generate(float side, std::uint32_t inhabitants, std::uint64_t seed);

} // namespace throng::village
