#include "sim/village/world.h"

#include "core/bytes.h"
#include "core/fingerprint.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace throng::village {

namespace {

constexpr std::uint64_t kMagic = 0x3153474E4F524854ull; // "THRONGS1"
constexpr std::uint32_t kSaveVersion = 1; // to change with anything that save() writes

} // namespace

World::World(std::uint32_t villages, const ScenarioConfig& each, const RunOptions& options, MindKind mind, float playerSpeed, bool everyone)
    : jobs_(options.threads), everyone_(everyone), side_(0.0f), step_(playerSpeed * kDt) {
    RunOptions o = options;
    o.jobs = &jobs_;
    o.away = !everyone;
    for (std::uint32_t v = 0; v < villages; ++v) {
        ScenarioConfig s = each;
        s.seed = each.seed * 1000 + v;
        villages_.push_back(std::make_unique<VillageSimulation>(s, o, mind));
    }
    side_ = villages_.front()->worldSide();
}

// The loop is unrolled: along x, village v covers [v * pitch, v * pitch + side], and the last one is followed by the first.
Vec2 World::playerFrom(std::uint32_t v) const {
    const double pitch = side_ + kVillageGap, loop = pitch * villageCount();
    double x = std::fmod(static_cast<double>(step_) * tick_, loop) - pitch * v; // starts at the corner of village 0
    if (x > loop * 0.5) x -= loop;
    if (x < -loop * 0.5) x += loop;
    return {static_cast<float>(x), side_ * 0.5f};
}

float World::distance(std::uint32_t v) const {
    const float x = playerFrom(v).x;
    return std::max({0.0f, -x, x - side_});
}

std::uint32_t World::switchVillages() {
    std::uint32_t changed = 0;
    for (std::uint32_t v = 0; v < villageCount(); ++v) {
        VillageSimulation& s = *villages_[v];
        const float d = distance(v);
        if (!everyone_ && (s.away() ? d < kNearDistance : d > kFarDistance)) {
            s.setAway(!s.away());
            ++changed;
        }
        if (!s.away()) s.setCamera(playerFrom(v));
    }
    return changed;
}

void World::step() {
    away_.clear();
    for (std::uint32_t v = 0; v < villageCount(); ++v) {
        if (villages_[v]->away()) away_.push_back(v);
        else villages_[v]->step();
    }
    jobs_.run(static_cast<std::uint32_t>(away_.size()), [&](std::uint32_t task, std::uint32_t) { villages_[away_[task]]->step(); });
    ++tick_;
}

std::uint64_t World::stateHash() const {
    Fnv1a64 h;
    for (const auto& v : villages_) {
        const std::uint64_t one = v->stateHash();
        h.u32(static_cast<std::uint32_t>(one));
        h.u32(static_cast<std::uint32_t>(one >> 32));
    }
    return h.value();
}

std::vector<std::uint8_t> World::signature() const {
    ByteWriter w;
    w.all(villageCount(), side_, step_, everyone_);
    for (const auto& v : villages_) v->sign(w);
    return w.take();
}

// magic, version, checksum of what follows, signature, tick, villages.
std::vector<std::uint8_t> World::save(std::size_t* mapBytes) const {
    ByteWriter w;
    w.all(kMagic, kSaveVersion, std::uint64_t{0});
    const std::size_t start = w.size();
    w.list(signature());
    w.put(tick_);
    for (const auto& v : villages_) v->save(w);
    if (mapBytes) *mapBytes = w.mapBytes;
    std::vector<std::uint8_t> bytes = w.take();
    const std::uint64_t sum = checksum(std::span(bytes).subspan(start));
    std::memcpy(&bytes[start - sizeof(sum)], &sum, sizeof(sum));
    return bytes;
}

void World::load(std::span<const std::uint8_t> save) {
    ByteReader r(save);
    if (r.left() < sizeof(kMagic) || r.get<std::uint64_t>() != kMagic) throw std::runtime_error("this is not a save");
    if (r.get<std::uint32_t>() != kSaveVersion) throw std::runtime_error("the save comes from another version");
    const auto sum = r.get<std::uint64_t>();
    if (sum != checksum(save.last(r.left()))) throw std::runtime_error("the save is cut or damaged");
    std::vector<std::uint8_t> theirs;
    r.list(theirs);
    if (theirs != signature()) throw std::runtime_error("the save comes from another world: seed, size or options");
    r.all(tick_);
    for (const auto& v : villages_) v->load(r);
    if (r.left() > 0) throw std::runtime_error("the save is longer than it should");
}

} // namespace throng::village
