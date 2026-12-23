#pragma once

#include "bench/options.h"
#include "sim/village/talk_inspect.h"

#include <raylib.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace throng {

// Track B3 in the viewer: the people talk, and a click on someone asks them two questions. "What's new?" lists what they know;
// a click on one of the news asks "who told you?", back to a witness, and shows on the map everyone who knows it.
class TalkView {
public:
    TalkView(village::VillageSimulation& village, const Options& options);

    void step(); // after each step of the village
    void handleClick(Vector2 mouse, const Camera2D& camera);
    void select(std::uint32_t id) { selected_ = id, event_ = village::kNone; }
    void askAbout(std::uint32_t rank); // the news number `rank` of the one selected
    std::uint32_t selected() const { return selected_; }

    Color colorOf(std::uint32_t id) const;
    void drawWorld(const Camera2D& camera) const; // inside BeginMode2D
    void drawPanel();                             // in pixels, above the map
    static constexpr float kPanelWidth = 470.0f;

private:
    struct Said {
        std::uint32_t tick = 0, other = village::kNone;
        bool heard = false;
        std::string text;
    };
    static constexpr std::size_t kSaid = 8;
    struct Past {
        std::array<Said, kSaid> lines;
        std::uint8_t next = 0;
    };
    void writeLine(float& y, const std::string& text, int size, Color color, float indent = 0.0f);

    village::VillageSimulation& village_;
    village::Talk talk_;
    std::vector<Past> past_; // by person
    std::uint32_t selected_ = village::kNone, event_ = village::kNone;
    std::vector<std::pair<Rectangle, std::uint32_t>> rows_; // what a click on the panel asks about, as last drawn
};

} // namespace throng
