// The city in a web page: one thread, the same simulation code as the native versions (same fingerprints, see
// docs/journal.md). The page (src/web/page.html) holds the texts and the controls and calls the functions exported here.

#include "core/clock.h"
#include "sim/avoid/scene.h"
#include "sim/city/lod.h"
#include "sim/simulation.h"

#include <emscripten/emscripten.h>
#include <raylib.h>
#include <raymath.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {

using namespace throng;

constexpr int kMaxTicksPerFrame = 3;      // beyond that the city runs slower than real time
constexpr float kNear = 40.0f, kFar = 80.0f; // m, the setting kept by step 7
constexpr Color kNearColor{240, 180, 60, 255}, kMiddleColor{80, 170, 250, 255}, kFarColor{170, 178, 196, 255};
constexpr Color kGround{24, 26, 30, 255}, kWall{70, 76, 92, 255};

struct App {
    std::unique_ptr<Simulation> sim;
    Lod lod;
    std::vector<AgentSnapshot> agents;
    Texture2D walls{}, disk{};
    Camera2D camera{};
    float metersInView = 90.0f; // along the smaller side of the free part of the canvas
    float left = 0.0f;          // pixels covered by the panel of the page
    float zoomSteps = 0.0f;     // asked by the buttons of the page
    double accumulator = 0.0;
    double msPerTick = 0.0;
    double speed = 1.0; // simulated time over real time
    bool paused = false;
};
App app;

void drawWalls() {
    const NavGrid& g = *app.sim->navGrid();
    Image img = GenImageColor(static_cast<int>(g.width), static_cast<int>(g.height), kGround);
    for (std::uint32_t y = 0; y < g.height; ++y)
        for (std::uint32_t x = 0; x < g.width; ++x)
            if (!g.walkable(g.index(x, y))) ImageDrawPixel(&img, static_cast<int>(x), static_cast<int>(y), kWall);
    if (app.walls.id != 0) UnloadTexture(app.walls);
    app.walls = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(app.walls, TEXTURE_FILTER_POINT);
}

Vector2 freeSize() { return {static_cast<float>(GetScreenWidth()) - app.left, static_cast<float>(GetScreenHeight())}; }
float zoomFor(float meters) { return std::min(freeSize().x, freeSize().y) / meters; }

// Keeps the city in view along one axis: in the middle if it fits, else no empty band beside it.
float keepInside(float target, float visible, float side) {
    return visible >= side ? side * 0.5f : std::clamp(target, visible * 0.5f, side - visible * 0.5f);
}

void moveCamera() {
    const float side = app.sim->worldSide();
    const Vector2 size = freeSize();
    app.camera.offset = {app.left + size.x * 0.5f, size.y * 0.5f};
    auto zoom = [&](float steps) {
        app.metersInView = std::clamp(app.metersInView * std::pow(0.88f, steps), 12.0f, side * 1.05f);
        app.camera.zoom = zoomFor(app.metersInView);
    };
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        app.camera.target = Vector2Subtract(app.camera.target, Vector2Scale(GetMouseDelta(), 1.0f / app.camera.zoom));
    if (const float wheel = GetMouseWheelMove(); wheel != 0.0f) {
        // The point under the mouse stays there.
        const Vector2 before = GetScreenToWorld2D(GetMousePosition(), app.camera);
        zoom(wheel > 0.0f ? 1.0f : -1.0f);
        app.camera.target = Vector2Add(app.camera.target, Vector2Subtract(before, GetScreenToWorld2D(GetMousePosition(), app.camera)));
    }
    zoom(app.zoomSteps); // also follows the size of the canvas
    app.zoomSteps = 0.0f;
    app.camera.target = {keepInside(app.camera.target.x, size.x / app.camera.zoom, side),
                         keepInside(app.camera.target.y, size.y / app.camera.zoom, side)};
}

void frame() {
    if (!app.sim) return;
    const double elapsed = std::min(static_cast<double>(GetFrameTime()), 0.25);
    int ticks = 0;
    if (!app.paused) {
        app.accumulator += elapsed;
        const std::int64_t start = nowNs();
        while (app.accumulator >= kDt && ticks < kMaxTicksPerFrame) {
            app.sim->step();
            app.accumulator -= kDt;
            ++ticks;
        }
        // Browsers round their clock, some to 1 ms: only the average over many ticks means something.
        if (ticks > 0) {
            const double ms = static_cast<double>(nowNs() - start) / 1e6 / ticks;
            app.msPerTick = app.msPerTick == 0.0 ? ms : 0.97 * app.msPerTick + 0.03 * ms;
        }
        if (ticks == kMaxTicksPerFrame) app.accumulator = std::min<double>(app.accumulator, kDt);
        if (elapsed > 0.0) app.speed = 0.97 * app.speed + 0.03 * std::min(1.0, ticks * static_cast<double>(kDt) / elapsed);
    }
    moveCamera();

    app.sim->snapshot(app.agents);
    const float side = app.sim->worldSide();
    const Vec2 middle{side * 0.5f, side * 0.5f};
    const Vector2 low = GetScreenToWorld2D({0.0f, 0.0f}, app.camera);
    const Vector2 high = GetScreenToWorld2D({static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())}, app.camera);
    // From far away agents are drawn larger than they are, or they would fade out.
    const float r = std::max(kAgentRadius, 1.1f / app.camera.zoom);

    BeginDrawing();
    ClearBackground(Color{14, 16, 20, 255});
    BeginMode2D(app.camera);
    DrawTexturePro(app.walls, {0.0f, 0.0f, static_cast<float>(app.walls.width), static_cast<float>(app.walls.height)},
                   {0.0f, 0.0f, side, side}, {0.0f, 0.0f}, 0.0f, WHITE);
    const Rectangle source{0.0f, 0.0f, static_cast<float>(app.disk.width), static_cast<float>(app.disk.height)};
    for (const AgentSnapshot& a : app.agents) {
        const Vec2 p = a.position;
        if (p.x < low.x - r || p.x > high.x + r || p.y < low.y - r || p.y > high.y + r) continue;
        const lod::Level level = lod::levelAt(app.lod, middle, p);
        const Color color = level.abstract ? kFarColor : level.ticks > 1 ? kMiddleColor : kNearColor;
        DrawTexturePro(app.disk, source, {p.x - r, p.y - r, 2.0f * r, 2.0f * r}, {0.0f, 0.0f}, 0.0f, color);
    }
    if (app.lod.on()) {
        const float line = 1.2f / app.camera.zoom;
        DrawRing({middle.x, middle.y}, kNear, kNear + line, 0.0f, 360.0f, 96, Fade(kNearColor, 0.6f));
        DrawRing({middle.x, middle.y}, kFar, kFar + line, 0.0f, 360.0f, 128, Fade(kMiddleColor, 0.6f));
    }
    EndMode2D();
    EndDrawing();
}

} // namespace

extern "C" {

// A new city. Same seed, same city: a run can be repeated.
EMSCRIPTEN_KEEPALIVE void throng_start(int agents, int levels) {
    ScenarioConfig scenario;
    scenario.agentCount = static_cast<std::uint32_t>(std::clamp(agents, 100, 100000));
    scenario.density = 0.25f;
    scenario.destinations = 10;
    RunOptions run;
    run.crowdRoutes = true;
    if (levels != 0) run.lod = Lod{kNear, kFar, kFar};
    app.sim = makeSimulation("city-flow-orca-simd", scenario, run);
    app.lod = run.lod;
    app.accumulator = app.msPerTick = 0.0;
    app.speed = 1.0;
    const float side = app.sim->worldSide();
    app.camera.target = {side * 0.5f, side * 0.5f};
    drawWalls();
}
EMSCRIPTEN_KEEPALIVE void throng_pause(int paused) { app.paused = paused != 0; }
// `left`: pixels of the canvas that the panel of the page covers.
EMSCRIPTEN_KEEPALIVE void throng_resize(int width, int height, int left) {
    SetWindowSize(width, height);
    app.left = static_cast<float>(left);
}
EMSCRIPTEN_KEEPALIVE void throng_zoom(double steps) { app.zoomSteps += static_cast<float>(steps); }
EMSCRIPTEN_KEEPALIVE double throng_ms_per_tick() { return app.msPerTick; }
EMSCRIPTEN_KEEPALIVE double throng_speed() { return app.speed; }
EMSCRIPTEN_KEEPALIVE int throng_tick() { return app.sim ? static_cast<int>(app.sim->tick()) : 0; }
EMSCRIPTEN_KEEPALIVE int throng_arrivals() { return app.sim ? static_cast<int>(app.sim->navStats()->arrivals) : 0; }

} // extern "C"

int main() {
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(960, 640, "ThrongHandling");
    // White disk with a soft edge, tinted per agent: every agent is then one quad of the same batch.
    Image img = GenImageColor(64, 64, BLANK);
    ImageDrawCircle(&img, 32, 32, 30, WHITE);
    app.disk = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&app.disk);
    SetTextureFilter(app.disk, TEXTURE_FILTER_TRILINEAR);
    emscripten_set_main_loop(frame, 0, false);
    return 0;
}
