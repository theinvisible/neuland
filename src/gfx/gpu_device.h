#pragma once
#include "core/types.h"

#include <SDL3/SDL_gpu.h>

struct SDL_Window;

namespace neuland::gfx {

// Alles, was ein Render-Frame braucht. Wird von GpuDevice::beginFrame gefuellt.
struct Frame {
    SDL_GPUCommandBuffer* cmd = nullptr;
    SDL_GPUTexture* swapchain = nullptr;
    SDL_GPURenderPass* pass = nullptr;
    u32 width = 0;
    u32 height = 0;
    // Der Szene-Pass (beginScenePass) hat die Swapchain schon gefuellt — der Haupt-Pass (HUD, ImGui)
    // laedt dann, statt zu loeschen.
    bool sceneDrawn = false;
};

class GpuDevice {
public:
    // preferLowPower waehlt bei Hybrid-Grafik die integrierte GPU. Eine **Start-Einstellung** (anders als
    // VSync, das auf Vulkan im Betrieb wechselt): das Geraet entsteht genau einmal, ein Wechsel braucht
    // einen Neustart.
    bool init(SDL_Window* window, bool vsync, bool preferLowPower = false);
    // Present-Modus setzen. Waehrend init immer; danach nur, wo canSwitchVsyncLive() (Vulkan) — der
    // D3D12-Backend laesst fuer ein Fenster, das schon gezeichnet hat, keine neue Swapchain zu (Details in
    // gpu_device.cpp). Nie zwischen beginFrame und endFrame rufen: die Swapchain-Textur des Frames wuerde
    // unter dem offenen Render-Pass zerstoert (die Aufrufer verzoegern auf den Frame-Anfang, Devlog 048).
    bool setVsync(bool vsync);
    bool vsync() const { return vsync_; }
    // Ob setVsync nach init noch wirkt. false auf D3D12 (M22-Befund) — dort bleibt VSync eine
    // Start-Einstellung und das Einstellungen-Fenster sagt "wirkt nach Neustart".
    bool canSwitchVsyncLive() const;
    // Der tatsaechliche Present-Modus: "vsync" | "mailbox" | "immediate" (ASCII — Debug-Panel und Log).
    const char* presentModeName() const;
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

    // --- 3D-Szene (Devlog 052) -------------------------------------------------------------------------------
    // Eigener Render-Pass *vor* dem Haupt-Pass: Farbe + Tiefenpuffer, auf Wunsch mit MSAA, das am Ende in die
    // Swapchain aufgeloest wird. Getrennt statt "Tiefe an den Haupt-Pass", weil Sprite-Batch und ImGui ihre
    // Pipelines ohne Tiefenziel gebaut haben — die bleiben so unveraendert und zeichnen danach ueber das Bild.
    // initScene waehlt Tiefenformat und Sample-Zahl (msaa 1 = aus; was der Treiber nicht kann, faellt auf die
    // naechstkleinere Stufe). Darf im Betrieb erneut gerufen werden (Devlog 057, ausserhalb eines Frames): die Ziele
    // des Szene-Passes entstehen dann neu — wer Pipelines fuer die alte Sample-Zahl hat, muss sie selbst neu bauen.
    bool initScene(int msaa);
    bool supportsSceneMsaa(int msaa) const; // kann die Grafikkarte diese Stufe fuer Farb- und Tiefenziel?
    SDL_GPUTextureFormat depthFormat() const { return depthFormat_; }
    SDL_GPUSampleCount sceneSamples() const { return samples_; }
    // Ausserhalb jedes anderen Passes aufrufen (Game::prepare, nach den Uploads). false = Ziele nicht anlegbar.
    bool beginScenePass(Frame& f, SDL_FColor clear);
    void endScenePass(Frame& f);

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
    SDL_GPUPresentMode present_ = SDL_GPU_PRESENTMODE_VSYNC; // was die Swapchain wirklich faehrt
    bool preferLowPower_ = false;
    bool initialized_ = false; // init durch: setVsync geht ab hier nur noch, wo canSwitchVsyncLive()
    bool inFrame_ = false;     // zwischen beginFrame und endFrame: kein Swapchain-Umbau

    // Ziele des Szene-Passes; entstehen beim ersten beginScenePass und bei jeder Groessenaenderung neu.
    bool ensureSceneTargets(u32 w, u32 h);
    void releaseSceneTargets();
    SDL_GPUTextureFormat depthFormat_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUSampleCount samples_ = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture* depthTex_ = nullptr;
    SDL_GPUTexture* msaaTex_ = nullptr; // nur bei samples_ > 1
    u32 sceneW_ = 0, sceneH_ = 0;
};

} // namespace neuland::gfx
