#include "app/talk_view.h"

#include "bench/talk_options.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace throng {

using namespace village;

namespace {

constexpr Color kPanel{12, 14, 18, 225}, kText{226, 230, 238, 255}, kDim{140, 148, 166, 255}, kAccent{240, 180, 60, 255};
constexpr Color kPlain{150, 158, 176, 255}, kTalking{0, 168, 136, 255}, kKnows{240, 180, 60, 255}, kUnaware{84, 90, 106, 255};

std::string clockAt(std::uint32_t tick) {
    const std::uint32_t minute = (kStartMinute + tick / kTicksPerMinute) % kMinutesPerDay;
    char text[8];
    std::snprintf(text, sizeof text, "%u:%02u", minute / 60, minute % 60);
    return text;
}

const char* doing(Action a) {
    switch (a) {
    case Action::Idle: return "doing nothing";
    case Action::Sleep: return "asleep";
    case Action::Work: return "at work";
    case Action::Eat: return "eating";
    case Action::Meet: return "with others";
    case Action::Wash: return "washing";
    default: return "";
    }
}

const char* moodName(Mood m) {
    constexpr const char* kNames[] = {"", ", cheerful", ", upset", ", tired"};
    return kNames[static_cast<std::size_t>(m)];
}

} // namespace

TalkView::TalkView(VillageSimulation& village, const Options& options)
    : village_(village), talk_(village, parseTalkBook(villageTalkText()), options.scenario.seed, talkOptions(options)), past_(village.agentCount()) {}

void TalkView::step() {
    talk_.step();
    for (const Line& l : talk_.lines()) {
        if (l.rule == kNoRule) continue;
        const Slots slots{l.speaker, l.listener, l.source, l.event == kNone ? nullptr : &talk_.events()[l.event], village_.tick(),
                          l.topic == Topic::News ? l.detail : std::uint8_t{0xFF}};
        const std::string text = fillSlots(talk_.book().texts[l.text], slots);
        for (const bool heard : {false, true}) {
            Past& past = past_[heard ? l.listener : l.speaker];
            past.lines[past.next] = {village_.tick(), heard ? l.speaker : l.listener, heard, text};
            past.next = static_cast<std::uint8_t>((past.next + 1) % kSaid);
        }
    }
}

void TalkView::askAbout(std::uint32_t rank) {
    if (selected_ == kNone) return;
    const std::vector<Memory> news = whatsNew(talk_, selected_);
    if (rank < news.size()) event_ = news[rank].event;
}

void TalkView::handleClick(Vector2 mouse, const Camera2D& camera) {
    if (selected_ != kNone && mouse.x < kPanelWidth) {
        for (const auto& [box, event] : rows_)
            if (CheckCollisionPointRec(mouse, box)) event_ = event == event_ ? kNone : event;
        return;
    }
    const Vector2 at = GetScreenToWorld2D(mouse, camera);
    float best = std::max(1.0f, 12.0f / camera.zoom); // m
    std::uint32_t nearest = kNone;
    for (std::uint32_t id = 0; id < village_.agentCount(); ++id) {
        const Vec2 p = village_.walkers().position(id);
        const float d = std::sqrt(lengthSquared(p - Vec2{at.x, at.y}));
        if (d < best) {
            best = d;
            nearest = id;
        }
    }
    select(nearest);
}

Color TalkView::colorOf(std::uint32_t id) const {
    if (event_ != kNone) return talk_.memories().find(id, event_) ? kKnows : kUnaware;
    return talk_.isTalking(id) ? kTalking : kPlain;
}

void TalkView::drawWorld(const Camera2D& camera) const {
    const float px = 1.0f / camera.zoom;
    const auto at = [&](std::uint32_t id) {
        const Vec2 p = village_.walkers().position(id);
        return Vector2{p.x, p.y};
    };
    if (event_ != kNone) {
        const Vec2 where = talk_.events()[event_].position;
        DrawCircleLinesV({where.x, where.y}, kSightRadius, kAccent);
        const std::vector<ChainLink> chain = whoToldYou(talk_, selected_, event_);
        for (std::size_t k = 0; k + 1 < chain.size(); ++k) DrawLineEx(at(chain[k + 1].id), at(chain[k].id), 2.0f * px, kAccent);
        for (const ChainLink& link : chain) DrawCircleLinesV(at(link.id), std::max(0.8f, 7.0f * px), kAccent);
    }
    if (selected_ != kNone) DrawRing(at(selected_), std::max(0.7f, 6.0f * px), std::max(0.9f, 9.0f * px), 0.0f, 360.0f, 24, WHITE);
}

// Wraps at the width of the panel.
void TalkView::writeLine(float& y, const std::string& text, int size, Color color, float indent) {
    const float left = 16.0f + indent, width = kPanelWidth - 16.0f - left;
    std::string line;
    const auto flush = [&] {
        DrawText(line.c_str(), static_cast<int>(left), static_cast<int>(y), size, color);
        y += static_cast<float>(size) + 5.0f;
        line.clear();
    };
    for (std::size_t begin = 0; begin < text.size();) {
        const std::size_t end = std::min(text.find(' ', begin), text.size());
        const std::string word = text.substr(begin, end - begin);
        const std::string longer = line.empty() ? word : line + ' ' + word;
        if (!line.empty() && static_cast<float>(MeasureText(longer.c_str(), size)) > width) {
            flush();
            line = word;
        } else {
            line = longer;
        }
        begin = end + 1;
    }
    flush();
}

void TalkView::drawPanel() {
    rows_.clear();
    const std::uint32_t now = village_.tick();
    if (selected_ == kNone) {
        DrawText("Click on someone to talk to them. Wheel: zoom. Right button: move.", 10, GetScreenHeight() - 28, 18, kDim);
        return;
    }
    DrawRectangle(0, 60, static_cast<int>(kPanelWidth), GetScreenHeight() - 60, kPanel);
    float y = 74.0f;
    writeLine(y, nameOf(selected_) + ", " + std::string(jobName(talk_.jobOf(selected_))), 24, kText);
    writeLine(y, std::string(village_.walkers().onGround(selected_) ? "on the way" : doing(village_.action(selected_))) + moodName(talk_.moodOf(selected_)), 16,
              kDim);
    y += 10.0f;
    writeLine(y, "What's new?", 20, kAccent);
    const std::vector<Memory> news = whatsNew(talk_, selected_);
    if (news.empty()) writeLine(y, "Nothing that I know of.", 16, kText);
    const float bottom = static_cast<float>(GetScreenHeight());
    for (std::size_t k = 0; k < news.size() && k < 6; ++k) {
        const float top = y;
        writeLine(y, tell(talk_, selected_, news[k], now), 16, news[k].event == event_ ? kAccent : kText, 8.0f);
        rows_.push_back({{0.0f, top, kPanelWidth, y - top}, news[k].event});
        y += 3.0f;
    }
    if (news.size() > 6) writeLine(y, "... and " + std::to_string(news.size() - 6) + " more", 14, kDim, 8.0f);
    if (event_ != kNone) {
        y += 8.0f;
        writeLine(y, "Who told you?", 20, kAccent);
        for (const ChainLink& link : whoToldYou(talk_, selected_, event_))
            writeLine(y,
                      nameOf(link.id) + (link.saw          ? " saw it, at " + clockAt(link.learned)
                                         : link.remembers ? " was told, at " + clockAt(link.learned)
                                                          : " has forgotten who told them"),
                      16, link.saw ? kAccent : kText, 8.0f);
        std::uint32_t knowing = 0;
        for (std::uint32_t id = 0; id < village_.agentCount(); ++id) knowing += talk_.memories().find(id, event_) != nullptr;
        writeLine(y, std::to_string(knowing) + " people remember it now", 14, kDim, 8.0f);
    }
    y += 8.0f;
    if (y > bottom - 60.0f) return;
    writeLine(y, "Last words", 20, kAccent);
    const Past& past = past_[selected_];
    // The last ones that fit, the oldest first.
    const auto fits = static_cast<std::size_t>(std::max(0.0f, (bottom - y) / 44.0f));
    for (std::size_t k = kSaid - std::min(kSaid, fits); k < kSaid; ++k) {
        const Said& s = past.lines[(past.next + k) % kSaid];
        if (s.other == kNone) continue;
        writeLine(y, clockAt(s.tick) + "  " + (s.heard ? firstNameOf(s.other) + ": " : "") + s.text, 16, s.heard ? kDim : kText, 8.0f);
    }
}

} // namespace throng
