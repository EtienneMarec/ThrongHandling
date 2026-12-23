#include "sim/nav/flow_field.h"

#include <algorithm>

namespace throng::nav {

namespace {

constexpr float kHalfSqrt2 = 0.70710678f;
constexpr std::int32_t kDx[8] = {1, -1, 0, 0, 1, -1, 1, -1};
constexpr std::int32_t kDy[8] = {0, 0, 1, -1, 1, 1, -1, -1};

} // namespace

Vec2 directionVector(std::uint8_t code) {
    if (code >= 8) return {0.0f, 0.0f};
    const float k = code < 4 ? 1.0f : kHalfSqrt2;
    return {static_cast<float>(kDx[code]) * k, static_cast<float>(kDy[code]) * k};
}

std::uint8_t directionCode(const NavGrid& grid, std::uint32_t from, std::uint32_t to) {
    const auto dx = static_cast<std::int32_t>(grid.cellX(to)) - static_cast<std::int32_t>(grid.cellX(from));
    const auto dy = static_cast<std::int32_t>(grid.cellY(to)) - static_cast<std::int32_t>(grid.cellY(from));
    for (std::uint8_t c = 0; c < 8; ++c)
        if (kDx[c] == dx && kDy[c] == dy) return c;
    return kUnreached;
}

std::uint32_t stepCell(const NavGrid& grid, std::uint32_t cell, std::uint8_t code) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(cell) + kDx[code] +
                                      static_cast<std::int64_t>(kDy[code]) * grid.width);
}

FlowFieldBuilder::FlowFieldBuilder(const NavGrid& grid)
    : grid_(&grid), cost_(grid.blocked.size(), 0), seen_(grid.blocked.size(), 0), closed_(grid.blocked.size(), 0) {}

void FlowFieldBuilder::begin(FlowField& field, std::uint32_t destination, const CrowdMap* crowd) {
    begin(field, std::span<const std::uint32_t>(&destination, 1), crowd);
}

void FlowFieldBuilder::begin(FlowField& field, std::span<const std::uint32_t> destinations, const CrowdMap* crowd) {
    if (++search_ == 0) {
        std::fill(seen_.begin(), seen_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        search_ = 1;
    }
    field_ = &field;
    crowd_ = crowd;
    field.destination = destinations.empty() ? kNoCell : destinations[0];
    field.direction.assign(grid_->blocked.size(), kUnreached);
    field.complete = false;
    open_.clear();
    status_ = Status::Running;
    for (const std::uint32_t destination : destinations) {
        if (destination >= grid_->blocked.size() || !grid_->walkable(destination) || seen_[destination] == search_) continue;
        seen_[destination] = search_;
        cost_[destination] = 0;
        field.direction[destination] = kArrived;
        open_.push_back({0, destination});
        std::push_heap(open_.begin(), open_.end(), later);
    }
}

FlowFieldBuilder::Status FlowFieldBuilder::run(std::uint32_t budget, std::uint64_t& used) {
    std::uint32_t done = 0;
    while (status_ == Status::Running && done < budget) {
        if (open_.empty()) {
            status_ = Status::Done;
            field_->complete = true;
            break;
        }
        std::pop_heap(open_.begin(), open_.end(), later);
        const Open top = open_.back();
        open_.pop_back();
        if (closed_[top.cell] == search_ || top.cost != cost_[top.cell]) continue;
        closed_[top.cell] = search_;
        ++done;
        // Steps are symmetric (same cost both ways, same corner rule), so the neighbors a path can step to are the
        // cells that can step here.
        forEachStep(*grid_, top.cell, [&](std::uint32_t next, std::uint32_t step) {
            if (closed_[next] == search_) return;
            // The path goes next -> top: it enters top, so top's extra cost counts.
            const std::uint8_t code = directionCode(*grid_, next, top.cell);
            const std::uint32_t c =
                top.cost + step + grid_->extra[top.cell] + (crowd_ ? crowd_->cost(top.cell, code) : 0);
            if (seen_[next] == search_ && c >= cost_[next]) return;
            seen_[next] = search_;
            cost_[next] = c;
            field_->direction[next] = code;
            open_.push_back({c, next});
            std::push_heap(open_.begin(), open_.end(), later);
        });
    }
    if (status_ == Status::Running && open_.empty()) {
        status_ = Status::Done;
        field_->complete = true;
    }
    used += done;
    return status_;
}

// Two directions per byte: 0 to 8, and 15 for kUnreached.
void FlowField::save(ByteWriter& w) const {
    w.all(destination, complete, static_cast<std::uint32_t>(direction.size()));
    for (std::size_t c = 0; c < direction.size(); c += 2) {
        const unsigned low = direction[c] & 15u, high = c + 1 < direction.size() ? direction[c + 1] & 15u : 0u;
        w.put(static_cast<std::uint8_t>(low | high << 4));
    }
}

void FlowField::load(ByteReader& r) {
    destination = r.get<std::uint32_t>();
    complete = r.get<bool>();
    direction.resize(r.get<std::uint32_t>());
    const auto code = [](unsigned bits) { return bits == 15u ? kUnreached : static_cast<std::uint8_t>(bits); };
    for (std::size_t c = 0; c < direction.size(); c += 2) {
        const unsigned both = r.get<std::uint8_t>();
        direction[c] = code(both & 15u);
        if (c + 1 < direction.size()) direction[c + 1] = code(both >> 4);
    }
}

// Every cell of the frontier is in open_, with its cost; those not in it and with a direction are closed. Costs of closed cells are
// never read again.
void FlowFieldBuilder::save(ByteWriter& w) const {
    w.put(static_cast<std::uint32_t>(open_.size()));
    for (const Open& o : open_) w.all(o.cost, o.cell);
    std::uint8_t bits = 0;
    for (std::size_t c = 0; c < closed_.size(); ++c) {
        bits = static_cast<std::uint8_t>(bits | (closed_[c] == search_ ? 1u : 0u) << (c % 8));
        if (c % 8 == 7 || c + 1 == closed_.size()) {
            w.put(bits);
            bits = 0;
        }
    }
}

void FlowFieldBuilder::load(ByteReader& r, FlowField& field, const CrowdMap* crowd) {
    field_ = &field;
    crowd_ = crowd;
    search_ = 1;
    status_ = Status::Running;
    std::fill(seen_.begin(), seen_.end(), 0u);
    std::fill(closed_.begin(), closed_.end(), 0u);
    open_.resize(r.get<std::uint32_t>());
    for (Open& o : open_) {
        r.all(o.cost, o.cell);
        // A cell may be there several times: its cost is the smallest one.
        cost_.at(o.cell) = seen_[o.cell] == 1 ? std::min(cost_[o.cell], o.cost) : o.cost;
        seen_[o.cell] = 1;
    }
    std::uint8_t bits = 0;
    for (std::size_t c = 0; c < closed_.size(); ++c) {
        if (c % 8 == 0) bits = r.get<std::uint8_t>();
        if ((bits >> (c % 8) & 1u) == 0) continue;
        seen_[c] = closed_[c] = 1;
    }
}

} // namespace throng::nav
