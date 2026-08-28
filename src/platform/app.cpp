#include "platform/app.h"

#include "core/log.h"
#include "platform/paths.h"
#include "sim/world.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>

#include <algorithm>
#include <cmath>

namespace anno {

bool App::init(const AppConfig& cfg) {
    SDL_SetAppMetadata(cfg.title, "0.1.0", "at.iteas.anno-poc");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        log::error("SDL_Init failed: {}", SDL_GetError());
        return false;
    }
    paths::init();

    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    window_ = SDL_CreateWindow(cfg.title, cfg.width, cfg.height, flags);
    if (!window_) {
        log::error("SDL_CreateWindow failed: {}", SDL_GetError());
        return false;
    }

    if (!gpu_.init(window_, cfg.vsync)) return false;
    if (!initImGui()) return false;

    SDL_ShowWindow(window_);

    stats_.displayScale = SDL_GetWindowDisplayScale(window_);
    stats_.pixelDensity = SDL_GetWindowPixelDensity(window_);
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    stats_.pixelWidth = static_cast<u32>(pw);
    stats_.pixelHeight = static_cast<u32>(ph);
    log::info("Window {}x{} px, displayScale={:.2f}, pixelDensity={:.2f}", pw, ph, stats_.displayScale,
              stats_.pixelDensity);
    return true;
}

bool App::initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    // Kein NavEnableKeyboard: es setzte WantCaptureKeyboard, sobald ein Fenster Nav-Fokus hatte, und schluckte die
    // Spiel-Hotkeys (Devlog 007/012). Das Debug-Panel (F1) braucht keine Tastatur-Navigation.
    io.IniFilename = nullptr; // keine imgui.ini neben der Exe

    // Fonts fuer HiDPI: Skalierung der Style-Werte, Font wird vom Backend hochskaliert.
    const float scale = SDL_GetWindowDisplayScale(window_);
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetStyle().FontScaleDpi = scale;

    if (!ImGui_ImplSDL3_InitForSDLGPU(window_)) {
        log::error("ImGui_ImplSDL3_InitForSDLGPU failed");
        return false;
    }
    ImGui_ImplSDLGPU3_InitInfo info{};
    info.Device = gpu_.handle();
    info.ColorTargetFormat = gpu_.swapchainFormat();
    info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    if (!ImGui_ImplSDLGPU3_Init(&info)) {
        log::error("ImGui_ImplSDLGPU3_Init failed");
        return false;
    }
    imguiReady_ = true;
    return true;
}

void App::shutdownImGui() {
    if (!imguiReady_) return;
    SDL_WaitForGPUIdle(gpu_.handle());
    ImGui_ImplSDLGPU3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    imguiReady_ = false;
}

void App::pollEvents(IGame& game) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        switch (e.type) {
        case SDL_EVENT_QUIT:
            running_ = false;
            break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (e.window.windowID == SDL_GetWindowID(window_)) running_ = false;
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            stats_.pixelWidth = static_cast<u32>(e.window.data1);
            stats_.pixelHeight = static_cast<u32>(e.window.data2);
            break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            stats_.displayScale = SDL_GetWindowDisplayScale(window_);
            stats_.pixelDensity = SDL_GetWindowPixelDensity(window_);
            log::info("Display scale changed: {:.2f}", stats_.displayScale);
            break;
        default:
            break;
        }
        game.event(e);
    }
}

int App::run(IGame& game) {
    if (!game.init(*this)) {
        log::error("game init failed");
        return 1;
    }

    running_ = true;
    const f64 freq = static_cast<f64>(SDL_GetPerformanceFrequency());
    u64 prev = SDL_GetPerformanceCounter();
    f64 accumulator = 0.0;
    f64 fpsTimer = 0.0;
    u64 fpsFrames = 0;

    while (running_) {
        const u64 now = SDL_GetPerformanceCounter();
        f64 dt = static_cast<f64>(now - prev) / freq;
        prev = now;
        dt = std::min(dt, 0.25); // Nach Breakpoint/Fensterverschieben nicht aufholen
        stats_.frameMs = dt * 1000.0;

        pollEvents(game);
        if (!running_) break;

        accumulator += dt * static_cast<f64>(stats_.timeScale); // 0 = Pause
        int ticksThisFrame = 0;
        while (accumulator >= sim::kTickSeconds) {
            game.tick(sim::kTickSeconds);
            accumulator -= sim::kTickSeconds;
            ++stats_.ticks;
            if (++ticksThisFrame >= 8) { // Nachhol-Spirale vermeiden (4x bei 10 Hz = 4 Ticks je 100 ms)
                accumulator = std::fmod(accumulator, sim::kTickSeconds);
                break;
            }
        }
        const f32 alpha = static_cast<f32>(accumulator / sim::kTickSeconds);
        game.frame(dt, alpha);

        // FPS-Mittel ueber 0.5 s
        fpsTimer += dt;
        ++fpsFrames;
        if (fpsTimer >= 0.5) {
            stats_.fps = static_cast<f64>(fpsFrames) / fpsTimer;
            fpsTimer = 0.0;
            fpsFrames = 0;
        }

        ImGui_ImplSDLGPU3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        game.gui();
        ImGui::Render();
        ImDrawData* drawData = ImGui::GetDrawData();

        gfx::Frame f;
        if (!gpu_.beginFrame(f)) {
            SDL_Delay(10); // minimiert
            continue;
        }
        game.prepare(f);
        ImGui_ImplSDLGPU3_PrepareDrawData(drawData, f.cmd);
        gpu_.beginMainPass(f, SDL_FColor{0.09f, 0.22f, 0.36f, 1.f});
        game.render(f);
        ImGui_ImplSDLGPU3_RenderDrawData(drawData, f.cmd, f.pass);
        gpu_.endMainPass(f);
        gpu_.endFrame(f);
        ++stats_.frames;
    }

    game.shutdown();
    return 0;
}

void App::shutdown() {
    shutdownImGui();
    gpu_.shutdown();
    if (window_) SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
}

} // namespace anno
