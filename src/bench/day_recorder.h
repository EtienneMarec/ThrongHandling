#pragma once

#include "sim/nav/city.h"
#include "sim/village/village_sim.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace throng {

// The day for tools/village_video.py. Header: people, width, height, cell size, then the role of every cell (0 street, 1 square,
// 2 home, 3 workshop, 4 tavern; + 128 on walls). Then for every frame and person: x and y in 1/65535 of the side, and the action,
// + 256 once there.
class DayRecorder {
public:
    bool open(const std::string& path, const village::VillageSimulation& sim) {
        const auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        file_.open(path, std::ios::binary);
        const NavGrid& map = sim.village().grid;
        const std::uint32_t header[3] = {sim.agentCount(), map.width, map.height};
        file_.write(reinterpret_cast<const char*>(header), sizeof header);
        file_.write(reinterpret_cast<const char*>(&map.cellSize), sizeof map.cellSize);
        std::vector<std::uint8_t> roles(map.blocked.size());
        for (std::uint32_t cell = 0; cell < roles.size(); ++cell) {
            for (const village::Building& b : sim.village().buildings)
                if (map.cellX(cell) - b.x < city::kBlock && map.cellY(cell) - b.y < city::kBlock)
                    roles[cell] = static_cast<std::uint8_t>(1 + static_cast<std::uint32_t>(b.role));
            if (map.blocked[cell]) roles[cell] |= 128;
        }
        file_.write(reinterpret_cast<const char*>(roles.data()), static_cast<std::streamsize>(roles.size()));
        return static_cast<bool>(file_);
    }
    void add(const village::VillageSimulation& sim) {
        frame_.clear();
        const float scale = 65535.0f / sim.worldSide();
        for (std::uint32_t id = 0; id < sim.agentCount(); ++id) {
            const Vec2 p = sim.walkers().position(id);
            frame_.push_back(static_cast<std::uint16_t>(std::clamp(p.x * scale, 0.0f, 65535.0f)));
            frame_.push_back(static_cast<std::uint16_t>(std::clamp(p.y * scale, 0.0f, 65535.0f)));
            frame_.push_back(static_cast<std::uint16_t>(static_cast<std::uint32_t>(sim.action(id)) + (sim.walkers().onGround(id) ? 0 : 256)));
        }
        file_.write(reinterpret_cast<const char*>(frame_.data()), static_cast<std::streamsize>(frame_.size() * sizeof frame_[0]));
    }

private:
    std::ofstream file_;
    std::vector<std::uint16_t> frame_;
};

} // namespace throng
