#pragma once
#include "core/types.h"

#include <SDL3/SDL_gpu.h>

struct SDL_Window;

namespace anno::gfx {

// Alles, was ein Render-Frame braucht. Wird von GpuDevice::beginFrame gefuellt.
struct Frame {
    SDL_GPUCommandBuffer* cmd = nullptr;
    SDL_GPUTexture* swapchain = nullptr;
    SDL_GPURenderPass* pass = nullptr;
    u32 width = 0;
    u32 height = 0;
};

class GpuDevice {
public:
    // preferLowPower waehlt bei Hybrid-Grafik die integrierte GPU. Wie VSync eine **Start-Einstellung**:
    // das Geraet entsteht genau einmal, ein Wechsel braucht einen Neustart.
    bool init(SDL_Window* window, bool vsync, bool preferLowPower = false);
    // Present-Modus setzen. Wirkt nur waehrend init: der D3D12-Backend laesst fuer ein Fenster, das schon
    // gezeichnet hat, keine neue Swapchain zu (Details in gpu_device.cpp). VSync ist darum eine
    // Start-Einstellung — das Einstellungen-Fenster sagt "wirkt nach Neustart".
    bool setVsync(bool vsync);
    bool vsync() const { return vsync_; }
    // Womit das laufende Geraet erzeugt wurde — das Einstellungen-Fenster vergleicht damit und sagt
    // "wirkt nach dem Neustart", wenn der Haken davon abweicht.
    bool preferLowPower() const { return preferLowPower_; }
    void shutdown();

    // Holt Command-Buffer + Swapchain-Textur. false = Fenster minimiert / nichts zu zeichnen
    // (Command-Buffer ist dann bereits verworfen).
    bool beginFrame(Frame& f);
    void beginMainPass(Frame& f, SDL_FColor clear);
    void endMainPass(Frame& f);
    void endFrame(Frame& f);

    SDL_GPUDevice* handle() const { return dev_; }
    SDL_GPUTextureFormat swapchainFormat() const;
    const char* driver() const;
    // Name des Adapters, wie ihn der Systemtreiber meldet ("NVIDIA GeForce RTX 4090",
    // "llvmpipe (LLVM 15.0.4, 256 bits)", ...). Das Format ist voellig uneinheitlich und aendert sich mit
    // Treiber-Updates — nur anzeigen, nie parsen. Meldet das Backend nichts, kommt "unbekannt".
    const char* deviceName() const;

private:
    SDL_GPUDevice* dev_ = nullptr;
    SDL_Window* win_ = nullptr;
    bool vsync_ = true;
    bool preferLowPower_ = false;
    bool initialized_ = false; // init durch: danach ist der Present-Modus festgenagelt
};

} // namespace anno::gfx
