#pragma once
#include "core/types.h"
#include "gfx/gpu_device.h"
#include "platform/frame_limiter.h"

#include <SDL3/SDL_events.h>

struct SDL_Window;

namespace neuland {

struct AppConfig {
    const char* title = "Neuland";
    int width = 1600;
    int height = 900;
    bool vsync = true;
    bool fullscreen = false; // M22: aus settings.json, vor dem Fenster gelesen
    bool preferLowPowerGpu = false; // Hybrid-Grafik: integrierte GPU bevorzugen (settings.json / --lowpower)
};

class App;

// Das Spiel haengt sich hier ein. App kuemmert sich um Fenster, GPU, ImGui und den Loop.
class IGame {
public:
    virtual ~IGame() = default;
    virtual bool init(App& app) = 0;
    virtual void shutdown() = 0;
    // Anfang des Frames, vor den Events: das Spiel schickt seine Commands ab und pachtet den Snapshot,
    // den alle Callbacks dieses Frames sehen. Seit M15 tickt die Sim auf ihrem eigenen Thread mit eigener
    // Uhr — der Loop hier hat keinen Akkumulator mehr (THREADING.md §12).
    virtual void beginFrame(f64 dt) { (void)dt; }
    virtual void frame(f64 dt) = 0;                 // einmal pro Render-Frame, vor dem Zeichnen
    virtual void prepare(gfx::Frame& f) { (void)f; } // Command-Buffer da, noch kein Render-Pass: Uploads/Copy-Passes
    virtual void render(gfx::Frame& f) = 0;         // innerhalb des Haupt-Render-Pass
    virtual void gui() = 0;                         // ImGui-Aufbau
    virtual void event(const SDL_Event& e) { (void)e; }
};

class App {
public:
    struct Stats {
        f64 fps = 0;
        f64 frameMs = 0;
        u64 frames = 0;
        f32 displayScale = 1.f;     // OS-DPI-Skalierung (1.0, 1.25, 1.5, 2.0 ...)
        f32 pixelDensity = 1.f;     // Pixel pro Fenster-Koordinate (Wayland/macOS)
        u32 pixelWidth = 0;
        u32 pixelHeight = 0;
    };

    bool init(const AppConfig& cfg);
    int run(IGame& game);
    void shutdown();

    void requestQuit() { running_ = false; }

    // Highest frame rate of the loop, 0 = no limit. The game sets it every frame from the settings (devlog 107).
    void setFpsLimit(int fps) { fpsLimit_ = fps; }
    // Refresh rate of the display the window is on, rounded (59.94 -> 60); 0 = unknown.
    int refreshHz() const { return refreshHz_; }
    // Browser: the tab is in the background, nothing is drawn (devlog 110). Always false elsewhere.
    bool hidden() const { return hidden_; }

    gfx::GpuDevice& gpu() { return gpu_; }
    const gfx::GpuDevice& gpu() const { return gpu_; }
    SDL_Window* window() const { return window_; }
    const Stats& stats() const { return stats_; }

private:
    bool initImGui();
    void shutdownImGui();
    void pollEvents(IGame& game);
    void updateRefreshHz();

    SDL_Window* window_ = nullptr;
    gfx::GpuDevice gpu_;
    Stats stats_;
    FrameLimiter limiter_;
    int fpsLimit_ = 0;
    int refreshHz_ = 0;
    bool running_ = false;
    bool hidden_ = false;
    bool pace_ = true; // browser: wait for the screen (false with --novsync)
    bool imguiReady_ = false;
};

} // namespace neuland
