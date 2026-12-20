#include "core/fingerprint.h"

#include <stdexcept>

namespace throng {

std::uint64_t fingerprint(std::span<const AgentSnapshot> agents) {
    Fnv1a64 h;
    h.u32(static_cast<std::uint32_t>(agents.size()));
    for (std::size_t i = 0; i < agents.size(); ++i) {
        const AgentSnapshot& a = agents[i];
        if (i > 0 && a.id <= agents[i - 1].id) {
            throw std::invalid_argument("fingerprint: snapshot must be sorted by strictly increasing id");
        }
        h.u32(a.id);
        h.f32(a.position.x);
        h.f32(a.position.y);
        h.f32(a.velocity.x);
        h.f32(a.velocity.y);
    }
    return h.value();
}

namespace {

bool sameBits(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

} // namespace

Divergence firstDifference(std::span<const AgentSnapshot> a, std::span<const AgentSnapshot> b) {
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    for (std::size_t i = 0; i < n; ++i) {
        const AgentSnapshot& x = a[i];
        const AgentSnapshot& y = b[i];
        if (x.id != y.id) return {true, i, x.id, "id", static_cast<float>(x.id), static_cast<float>(y.id)};
        const struct {
            std::string_view name;
            float va, vb;
        } fields[] = {
            {"position.x", x.position.x, y.position.x},
            {"position.y", x.position.y, y.position.y},
            {"velocity.x", x.velocity.x, y.velocity.x},
            {"velocity.y", x.velocity.y, y.velocity.y},
        };
        for (const auto& f : fields) {
            if (!sameBits(f.va, f.vb)) return {true, i, x.id, f.name, f.va, f.vb};
        }
    }
    if (a.size() != b.size()) {
        return {true, n, 0, "count", static_cast<float>(a.size()), static_cast<float>(b.size())};
    }
    return {};
}

} // namespace throng
