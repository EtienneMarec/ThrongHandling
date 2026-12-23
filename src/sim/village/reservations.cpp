#include "sim/village/reservations.h"

#include <algorithm>
#include <stdexcept>

namespace throng::village {

Reservations::Reservations(std::span<const SmartObject> objects, std::uint32_t inhabitants)
    : taken_(objects.size(), 0), holdings_(inhabitants) {
    places_.reserve(objects.size());
    for (const SmartObject& o : objects) {
        places_.push_back(o.places);
        group_.push_back(groupOf(o.room, offer(o.kind).need));
        if (group_.back() >= open_.size()) open_.resize(groupOf(o.room + 1, Need{}), 0);
        open_[group_.back()] += o.places > 0;
    }
}

void Reservations::grant(std::span<const Request> requests, std::uint32_t expires, std::vector<std::uint32_t>& refused) {
    for (std::size_t i = 0; i < requests.size(); ++i) {
        const Request& r = requests[i];
        if (i > 0 && r.inhabitant <= requests[i - 1].inhabitant)
            throw std::invalid_argument("requests must be in ascending id, one per inhabitant");
        if (r.object == kNone) {
            release(r.inhabitant);
            continue;
        }
        Holding& h = holdings_[r.inhabitant];
        if (h.object == r.object) {
            if (!h.inUse()) h.expires = expires;
            continue;
        }
        if (!hasRoom(r.object)) {
            refused.push_back(r.inhabitant);
            continue;
        }
        release(r.inhabitant);
        if (++taken_[r.object] == places_[r.object]) --open_[group_[r.object]];
        h = {r.object, expires};
    }
}

bool Reservations::arrive(std::uint32_t inhabitant) {
    Holding& h = holdings_[inhabitant];
    if (!h.any()) return false;
    h.expires = kNone;
    return true;
}

void Reservations::release(std::uint32_t inhabitant) {
    Holding& h = holdings_[inhabitant];
    if (h.any() && taken_[h.object]-- == places_[h.object]) ++open_[group_[h.object]];
    h = {};
}

void Reservations::expire(std::uint32_t tick, std::vector<std::uint32_t>& lost) {
    for (std::uint32_t id = 0; id < holdings_.size(); ++id) {
        if (!holdings_[id].any() || holdings_[id].inUse() || holdings_[id].expires > tick) continue;
        release(id);
        lost.push_back(id);
    }
}

void Reservations::hash(Fnv1a64& h) const {
    for (const std::uint8_t t : taken_) h.byte(t);
    for (const Holding& held : holdings_) {
        h.u32(held.object);
        h.u32(held.expires);
    }
}

void Reservations::save(ByteWriter& w) const {
    for (const Holding& h : holdings_) w.all(h.object, h.expires);
}

void Reservations::load(ByteReader& r) {
    std::fill(taken_.begin(), taken_.end(), std::uint8_t{0});
    for (Holding& h : holdings_) {
        r.all(h.object, h.expires);
        if (h.any()) ++taken_.at(h.object);
    }
    std::fill(open_.begin(), open_.end(), 0u);
    for (std::size_t o = 0; o < places_.size(); ++o) open_[group_[o]] += taken_[o] < places_[o];
}

std::string Reservations::check() const {
    std::vector<std::uint32_t> open(open_.size(), 0);
    for (std::size_t o = 0; o < places_.size(); ++o) open[group_[o]] += taken_[o] < places_[o];
    if (open != open_) return "a room miscounts its objects with room";
    return audit(places_, taken_, holdings_);
}

std::string audit(std::span<const std::uint8_t> places, std::span<const std::uint8_t> taken,
                  std::span<const Holding> holdings) {
    std::vector<std::uint32_t> holders(places.size(), 0);
    for (std::size_t id = 0; id < holdings.size(); ++id) {
        if (!holdings[id].any()) continue;
        if (holdings[id].object >= places.size()) return "inhabitant " + std::to_string(id) + " holds an unknown object";
        ++holders[holdings[id].object];
    }
    for (std::size_t o = 0; o < places.size(); ++o) {
        if (holders[o] > places[o]) return "object " + std::to_string(o) + " has more holders than places";
        if (holders[o] != taken[o]) return "object " + std::to_string(o) + " counts places that nobody holds, or misses some";
    }
    return {};
}

} // namespace throng::village
