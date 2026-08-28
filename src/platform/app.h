#pragma once
#include "core/types.h"
#include "gfx/gpu_device.h"

#include <SDL3/SDL_events.h>

#include <algorithm>

struct SDL_Window;

namespace anno {

struct AppConfig {
    const char* title = "anno-poc";
    int width = 1600;
    int height = 900;
    bool vsync = true;
};

class App;

// Das Spiel haengt sich hier ein. App kuemmert sich um Fenster, GPU, ImGui und den Loop.
class IGame {
public:
    virtual ~IGame() = default;
    virtual bool init(App& app) = 0;
    virtual void shutdown() = 0;
    virtual void tick(f64 dt) = 0;                  // fixed 10 Hz Sim-Tick
    virtual void frame(f64 dt, f32 alpha) = 0;      // einmal pro Render-Frame, vor dem Zeichnen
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
        u64 ticks = 0;
        f32 displayScale = 1.f;     // OS-DPI-Skalierung (1.0, 1.25, 1.5, 2.0 ...)
        f32 pixelDensity = 1.f;     // Pixel pro Fenster-Koordinate (Wayland/macOS)
        u32 pixelWidth = 0;
        u32 pixelHeight = 0;
        f32 timeScale = 1.f;        // Spieltempo: 0 = Pause, 1/2/4 (M8 HUD)
    };

    bool init(const AppConfig& cfg);
    int run(IGame& game);
    void shutdown();

    void requestQuit() { running_ = false; }
    // Sim-Tempo: der Akkumulator zaehlt dt * timeScale; 0 haelt die Sim an, Rendering/Kamera laufen weiter.
    void setTimeScale(f32 s) { stats_.timeScale = std::max(0.f, s); }

    gfx::GpuDevice& gpu() { return gpu_; }
    const gfx::GpuDevice& gpu() const { return gpu_; }
    SDL_Window* window() const { return window_; }
    const Stats& stats() const { return stats_; }

private:
    bool initImGui();
    void shutdownImGui();
    void pollEvents(IGame& game);

    SDL_Window* window_ = nullptr;
    gfx::GpuDevice gpu_;
    Stats stats_;
    bool running_ = false;
    bool imguiReady_ = false;
};

} // namespace anno
