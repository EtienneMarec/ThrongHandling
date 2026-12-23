#include "app/viewer.h"

#include "app/talk_view.h"

#include "core/clock.h"
#include "sim/avoid/avoid_sim.h"
#include "sim/simulation.h"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace throng {

namespace {

constexpr int kMaxTicksPerFrame = 4;   // beyond that the simulation runs slower than real time
constexpr float kDrawnRadius = 0.3f;   // meters, display only; step 6 agents have a real radius

} // namespace

int runViewer(const Options& o) {
    auto sim = makeSimulation(o.impl, o.scenario, o.run);
    if (!sim) {
        std::fprintf(stderr, "unknown implementation or unsupported options: %s\n", o.impl.c_str());
        return 2;
    }
    std::unique_ptr<TalkView> talk;
    if (o.talk) {
        auto* village = dynamic_cast<village::VillageSimulation*>(sim.get());
        if (!village) {
            std::fprintf(stderr, "--talk needs a village version that decides\n");
            return 2;
        }
        talk = std::make_unique<TalkView>(*village, o);
        if (o.select != 0xFFFFFFFF) talk->select(o.select);
    }
    for (std::uint32_t t = 0; t < o.startTick; ++t) {
        sim->step();
        if (talk) talk->step();
    }
    if (talk && o.news != 0xFFFFFFFF) talk->askAbout(o.news);

    // No FLAG_VSYNC_HINT, a 60 FPS cap instead. While the window is behind other windows, EndDrawing can
    // still slow down and stall after a few seconds, with or without vsync (see docs/journal.md); scripted
    // screenshots use --start-tick and few frames.
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    SetTargetFPS(60);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1280, 800, "ThrongHandling");

    // Step 5 versions: the walls, one texel per cell, drawn under the agents.
    Texture2D walls{};
    if (const NavGrid* grid = sim->navGrid()) {
        Image img = GenImageColor(static_cast<int>(grid->width), static_cast<int>(grid->height), BLANK);
        for (std::uint32_t y = 0; y < grid->height; ++y)
            for (std::uint32_t x = 0; x < grid->width; ++x)
                if (!grid->walkable(grid->index(x, y)))
                    ImageDrawPixel(&img, static_cast<int>(x), static_cast<int>(y), Color{70, 76, 92, 255});
        walls = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(walls, TEXTURE_FILTER_POINT);
    }

    std::vector<AgentSnapshot> snap;
    double accumulator = 0.0;
    double tickMsAverage = 0.0;
    std::uint32_t frame = 0;
    float zoom = 1.0f;       // wheel and right button, 1: everything in view
    Vector2 moved{0.0f, 0.0f}; // of the middle of the view, m

    while (!WindowShouldClose()) {
        // Fixed step: the simulation always advances by kDt, whatever the frame rate.
        accumulator += GetFrameTime();
        int steps = 0;
        while (accumulator >= kDt && steps < kMaxTicksPerFrame) {
            const std::int64_t start = nowNs();
            sim->step();
            if (talk) talk->step();
            const double ms = static_cast<double>(nowNs() - start) / 1e6;
            tickMsAverage = tickMsAverage == 0.0 ? ms : 0.95 * tickMsAverage + 0.05 * ms;
            accumulator -= kDt;
            ++steps;
        }
        if (steps == kMaxTicksPerFrame) accumulator = 0.0; // drop the backlog instead of spiraling

        sim->snapshot(snap);

        const float side = sim->worldSide();
        const float w = static_cast<float>(GetScreenWidth());
        const float h = static_cast<float>(GetScreenHeight());
        Camera2D camera{};
        const float left = talk ? TalkView::kPanelWidth : 0.0f; // the map never lies under the panel
        camera.offset = {(left + w) * 0.5f, h * 0.5f};
        // Step 6 scenes are not square.
        const NavGrid* extent = sim->navGrid();
        const float worldW = extent ? static_cast<float>(extent->width) * extent->cellSize : side;
        const float worldH = extent ? static_cast<float>(extent->height) * extent->cellSize : side;
        camera.target = {worldW * 0.5f, worldH * 0.5f};
        camera.zoom = std::min((w - left) / worldW, h / worldH) * 0.92f;
        const Vector2 mouse = GetMousePosition();
        if (const float wheel = GetMouseWheelMove(); wheel != 0.0f) {
            // What is under the mouse stays there.
            const float before = camera.zoom * zoom;
            zoom = std::clamp(zoom * std::pow(1.2f, wheel), 1.0f, 60.0f);
            const float after = camera.zoom * zoom;
            moved.x += (mouse.x - camera.offset.x) * (1.0f / before - 1.0f / after);
            moved.y += (mouse.y - camera.offset.y) * (1.0f / before - 1.0f / after);
        }
        camera.zoom *= zoom;
        if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            const Vector2 d = GetMouseDelta();
            moved.x -= d.x / camera.zoom;
            moved.y -= d.y / camera.zoom;
        }
        moved.x = std::clamp(moved.x, -worldW * 0.5f, worldW * 0.5f);
        moved.y = std::clamp(moved.y, -worldH * 0.5f, worldH * 0.5f);
        camera.target = {camera.target.x + moved.x, camera.target.y + moved.y};
        if (talk && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) talk->handleClick(mouse, camera);

        BeginDrawing();
        ClearBackground(Color{24, 26, 30, 255});
        BeginMode2D(camera);
        if (const NavGrid* grid = sim->navGrid()) {
            const auto gw = static_cast<float>(grid->width), gh = static_cast<float>(grid->height);
            DrawTexturePro(walls, {0.0f, 0.0f, gw, gh}, {0.0f, 0.0f, gw * grid->cellSize, gh * grid->cellSize}, {0.0f, 0.0f},
                           0.0f, WHITE);
        }
        DrawRectangleLinesEx({0.0f, 0.0f, worldW, worldH}, 2.0f / camera.zoom, Color{90, 96, 110, 255});
        const auto* avoid = dynamic_cast<const AvoidSimulation*>(sim.get());
        for (const AgentSnapshot& a : snap) {
            if (!sim->present(a.id)) continue;
            const bool other = avoid && avoid->scene().agents[a.id].direction < 0.0f;
            DrawCircleV({a.position.x, a.position.y}, avoid ? kAgentRadius : talk ? std::max(kDrawnRadius, 1.2f / camera.zoom) : kDrawnRadius,
                        talk ? talk->colorOf(a.id) : other ? Color{80, 170, 250, 255} : Color{240, 180, 60, 255});
        }
        if (talk) talk->drawWorld(camera);
        EndMode2D();

        char hud[256];
        std::snprintf(hud, sizeof hud, "%s  agents %u  tick %u  sim %.3f ms/tick  %d FPS  (render not timed)",
                      o.impl.c_str(), sim->agentCount(), sim->tick(), tickMsAverage, GetFPS());
        DrawRectangle(0, 0, static_cast<int>(w), 30, Color{0, 0, 0, 170});
        DrawText(hud, 10, 6, 20, RAYWHITE);
        if (const NavStats* nav = sim->navStats()) {
            char line[256];
            std::snprintf(line, sizeof line, "routes asked %llu  served %llu  waiting %llu  given up %llu",
                          static_cast<unsigned long long>(nav->requests), static_cast<unsigned long long>(nav->served),
                          static_cast<unsigned long long>(nav->requests - nav->served),
                          static_cast<unsigned long long>(nav->stuck));
            DrawRectangle(0, 30, static_cast<int>(w), 26, Color{0, 0, 0, 170});
            DrawText(line, 10, 34, 18, RAYWHITE);
        }
        if (talk) talk->drawPanel();
        EndDrawing();

        ++frame;
        if (o.frames != 0 && frame >= o.frames) {
            if (!o.screenshot.empty()) {
                Image img = LoadImageFromScreen();
                ExportImage(img, o.screenshot.c_str());
                UnloadImage(img);
            }
            break;
        }
    }

    if (walls.id != 0) UnloadTexture(walls);
    CloseWindow();
    return 0;
}

} // namespace throng
