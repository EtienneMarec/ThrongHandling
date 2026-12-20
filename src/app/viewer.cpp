#include "app/viewer.h"

#include "core/clock.h"
#include "sim/simulation.h"

#include <raylib.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace throng {

namespace {

constexpr int kMaxTicksPerFrame = 4;   // beyond that the simulation runs slower than real time
constexpr float kAgentRadius = 0.3f;   // meters, display only

} // namespace

int runViewer(const Options& o) {
    auto sim = makeSimulation(o.impl, o.scenario, o.run);
    if (!sim) {
        std::fprintf(stderr, "unknown implementation or unsupported options: %s\n", o.impl.c_str());
        return 2;
    }
    for (std::uint32_t t = 0; t < o.startTick; ++t) sim->step();

    // No FLAG_VSYNC_HINT, a 60 FPS cap instead. While the window is behind other windows, EndDrawing can
    // still slow down and stall after a few seconds, with or without vsync (see docs/journal.md); scripted
    // screenshots use --start-tick and few frames.
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    SetTargetFPS(60);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1280, 800, "ThrongHandling");

    std::vector<AgentSnapshot> snap;
    double accumulator = 0.0;
    double tickMsAverage = 0.0;
    std::uint32_t frame = 0;

    while (!WindowShouldClose()) {
        // Fixed step: the simulation always advances by kDt, whatever the frame rate.
        accumulator += GetFrameTime();
        int steps = 0;
        while (accumulator >= kDt && steps < kMaxTicksPerFrame) {
            const std::int64_t start = nowNs();
            sim->step();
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
        camera.offset = {w * 0.5f, h * 0.5f};
        camera.target = {side * 0.5f, side * 0.5f};
        camera.zoom = std::min(w, h) * 0.92f / side;

        BeginDrawing();
        ClearBackground(Color{24, 26, 30, 255});
        BeginMode2D(camera);
        DrawRectangleLinesEx({0.0f, 0.0f, side, side}, 2.0f / camera.zoom, Color{90, 96, 110, 255});
        for (const AgentSnapshot& a : snap) {
            DrawCircleV({a.position.x, a.position.y}, kAgentRadius, Color{240, 180, 60, 255});
        }
        EndMode2D();

        char hud[256];
        std::snprintf(hud, sizeof hud, "%s  agents %u  tick %u  sim %.3f ms/tick  %d FPS  (render not timed)",
                      o.impl.c_str(), sim->agentCount(), sim->tick(), tickMsAverage, GetFPS());
        DrawRectangle(0, 0, static_cast<int>(w), 30, Color{0, 0, 0, 170});
        DrawText(hud, 10, 6, 20, RAYWHITE);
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

    CloseWindow();
    return 0;
}

} // namespace throng
