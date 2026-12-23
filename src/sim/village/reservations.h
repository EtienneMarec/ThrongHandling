#pragma once

#include "core/bytes.h"
#include "core/fingerprint.h"
#include "sim/common/job_system.h"
#include "sim/village/village.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Who may use which smart object. An inhabitant holds one place at most: reserved while walking to it, then in use. There
// are never more holders than places.
//
// Threads: inhabitants decide in parallel, reading who holds what, and only ask (gatherRequests). Places are then given on
// one thread in ascending id, so the result does not depend on the threads. Whoever is refused keeps what they had and
// decides again later. Everything that changes the reservations runs on one thread.

namespace throng::village {

struct Request {
    std::uint32_t inhabitant;
    std::uint32_t object; // kNone: gives back the place held
};

// Asks decide(id, out) for every id in [0, inhabitants), on every thread; decide adds at most one request to `out`.
// Fills `requests` in ascending id. `perTask` is memory reused between calls.
template <typename Decide>
void gatherRequests(JobSystem& jobs, std::uint32_t inhabitants, std::vector<std::vector<Request>>& perTask,
                    std::vector<Request>& requests, Decide&& decide) {
    constexpr std::uint32_t kPerTask = 32; // 10,000 people make 333 decisions per tick
    const std::uint32_t tasks = (inhabitants + kPerTask - 1) / kPerTask;
    if (perTask.size() < tasks) perTask.resize(tasks);
    jobs.run(tasks, [&](std::uint32_t task, std::uint32_t) {
        perTask[task].clear();
        const std::uint32_t end = inhabitants - task * kPerTask < kPerTask ? inhabitants : (task + 1) * kPerTask;
        for (std::uint32_t id = task * kPerTask; id < end; ++id) decide(id, perTask[task]);
    });
    requests.clear();
    for (std::uint32_t task = 0; task < tasks; ++task)
        requests.insert(requests.end(), perTask[task].begin(), perTask[task].end());
}

struct Holding {
    std::uint32_t object = kNone;
    std::uint32_t expires = kNone; // tick when the place is lost unless the inhabitant has arrived; kNone once in use

    bool any() const { return object != kNone; }
    bool inUse() const { return any() && expires == kNone; }
};

class Reservations {
public:
    Reservations(std::span<const SmartObject> objects, std::uint32_t inhabitants);

    bool hasRoom(std::uint32_t object) const { return taken_[object] < places_[object]; }
    std::uint32_t taken(std::uint32_t object) const { return taken_[object]; }
    // Objects of the room that serve this need and have room.
    std::uint32_t openInRoom(std::uint32_t room, Need need) const { return open_[groupOf(room, need)]; }
    const Holding& holding(std::uint32_t inhabitant) const { return holdings_[inhabitant]; }

    // Gives the places asked for until the tick `expires`, first come first served in ascending id (throws
    // std::invalid_argument for any other order). A place given replaces the one held before. Asking again for the place
    // already held renews it. Adds to `refused` the ids that found no room.
    void grant(std::span<const Request> requests, std::uint32_t expires, std::vector<std::uint32_t>& refused);
    // The inhabitant has reached the reserved object. False if the reservation is gone.
    bool arrive(std::uint32_t inhabitant);
    // Gives the place back, if any.
    void release(std::uint32_t inhabitant);
    // Takes back the places reserved until `tick` or before; adds the ids that lost theirs to `lost`, in ascending order.
    void expire(std::uint32_t tick, std::vector<std::uint32_t>& lost);

    void hash(Fnv1a64& h) const;
    void save(ByteWriter& w) const;
    void load(ByteReader& r);
    // The first broken rule, empty if there is none (see audit below).
    std::string check() const;

private:
    static std::uint32_t groupOf(std::uint32_t room, Need need) { return room * kNeeds + static_cast<std::uint32_t>(need); }

    std::vector<std::uint8_t> places_, taken_; // by object
    std::vector<std::uint32_t> group_;         // by object: its room and need
    std::vector<std::uint32_t> open_;          // by group: objects with room
    std::vector<Holding> holdings_;            // by inhabitant
};

// Recounts the holders of every object: more holders than places, or a place taken by nobody, is a conflict.
std::string audit(std::span<const std::uint8_t> places, std::span<const std::uint8_t> taken,
                  std::span<const Holding> holdings);

} // namespace throng::village
