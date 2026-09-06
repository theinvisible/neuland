#include "gfx/gpu_device.h"

#include "core/log.h"

#include <SDL3/SDL.h>

namespace anno::gfx {

bool GpuDevice::init(SDL_Window* window, bool vsync, bool preferLowPower) {
    win_ = window;
    preferLowPower_ = preferLowPower;
#ifdef NDEBUG
    const bool debugMode = false;
#else
    const bool debugMode = true;
#endif
    // Ueber Properties statt SDL_CreateGPUDevice, weil nur dieser Weg die GPU-Wahl kennt: preferlowpower
    // bevorzugt die integrierte GPU. Auf Notebooks mit Hybrid-Grafik ist das oft die schnellere Wahl —
    // haengt der Bildschirm an der iGPU, muss sonst jedes Bild von der dedizierten GPU herueberkopiert
    // werden (gemessen unter KWin/Wayland: 66 fps auf der dGPU gegen 165 fps auf der iGPU).
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, debugMode);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_PREFERLOWPOWER_BOOLEAN, preferLowPower);
    dev_ = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (!dev_) {
        log::error("SDL_CreateGPUDeviceWithProperties failed: {}", SDL_GetError());
        return false;
    }
    if (!SDL_ClaimWindowForGPUDevice(dev_, win_)) {
        log::error("SDL_ClaimWindowForGPUDevice failed: {}", SDL_GetError());
        return false;
    }

#ifdef __linux__
    // 3 statt SDL-Vorgabe 2 — nur auf Linux, der Grund gilt nur dort. Haengt der Bildschirm an der
    // integrierten GPU und rendert das Spiel auf der dedizierten (Notebook mit Hybrid-Grafik), schiebt der
    // Kernel die Swapchain-Puffer in den Systemspeicher; der Zugriff darueber hat hohe Latenz, und im
    // **Vollbild** gibt KWin sie zusaetzlich spaet frei. Mit nur zwei Puffern wartet beginFrame dann auf
    // einen freien, verpasst den Vblank und faellt auf jeden 2.-3. — gemessen 12,4 ms allein im
    // SDL_WaitAndAcquireGPUSwapchainTexture. Der dritte Puffer versteckt die Latenz.
    // Gemessen (KWin 6.6.6/Wayland, RTX 5070 rendert, Panel an der Intel, Vollbild 2560x1600):
    // 63 fps mit 2, 154 fps mit 3. Fenster, XWayland und iGPU sind in beiden Faellen gleich schnell.
    // Preis ist ein Frame mehr Eingabelatenz. Windows bleibt bei der SDL-Vorgabe: dort treibt die
    // dedizierte GPU das Panel direkt (MUX), die Uebergabe entfaellt und zwei Puffer reichen.
    // Hintergrund: https://zamundaaa.github.io/wayland/2026/07/31/fixing-multi-gpu.html
    SDL_SetGPUAllowedFramesInFlight(dev_, 3);
#endif
    setVsync(vsync);
    initialized_ = true; // ab jetzt lehnt setVsync ab (siehe dort)

    log::info("GPU device: {} | driver={} swapchainFormat={} vsync={} lowpower={}", deviceName(), driver(),
              static_cast<int>(swapchainFormat()), vsync_ ? 1 : 0, preferLowPower_ ? 1 : 0);
    return true;
}

// Setzt den Present-Modus. **Nur aus init() heraus benutzbar**: sobald ein Frame gelaufen ist, lehnt der
// D3D12-Backend jede neue Swapchain fuer dasselbe Fenster ab ("Could not create swapchain! Zugriff
// verweigert 0x80070005") — auch nach SDL_WaitForGPUIdle und auch nach Release + neuem Claim; danach hat
// das Fenster keine Swapchain mehr und der Prozess stirbt im naechsten Frame. Deshalb ist VSync eine
// Start-Einstellung (settings.json wird in main.cpp vor dem Fenster gelesen), kein Schalter zur Laufzeit.
bool GpuDevice::setVsync(bool vsync) {
    if (!dev_ || !win_) return false;
    if (initialized_) return false; // siehe oben: nach dem ersten Frame nicht mehr moeglich
    SDL_GPUPresentMode present = SDL_GPU_PRESENTMODE_VSYNC;
    if (!vsync) {
        if (SDL_WindowSupportsGPUPresentMode(dev_, win_, SDL_GPU_PRESENTMODE_MAILBOX))
            present = SDL_GPU_PRESENTMODE_MAILBOX;
        else if (SDL_WindowSupportsGPUPresentMode(dev_, win_, SDL_GPU_PRESENTMODE_IMMEDIATE))
            present = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
    if (!SDL_SetGPUSwapchainParameters(dev_, win_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, present)) {
        log::warn("SDL_SetGPUSwapchainParameters failed: {}", SDL_GetError());
        return false;
    }
    // Ohne unterstuetzten Modus bleibt es bei VSync — dann darf das Haekchen auch nicht "aus" zeigen.
    vsync_ = present == SDL_GPU_PRESENTMODE_VSYNC;
    return true;
}

void GpuDevice::shutdown() {
    if (dev_) {
        SDL_WaitForGPUIdle(dev_);
        if (win_) SDL_ReleaseWindowFromGPUDevice(dev_, win_);
        SDL_DestroyGPUDevice(dev_);
    }
    dev_ = nullptr;
    win_ = nullptr;
    preferLowPower_ = false;
    initialized_ = false;
}

bool GpuDevice::beginFrame(Frame& f) {
    f = {};
    f.cmd = SDL_AcquireGPUCommandBuffer(dev_);
    if (!f.cmd) {
        log::error("SDL_AcquireGPUCommandBuffer failed: {}", SDL_GetError());
        return false;
    }
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(f.cmd, win_, &f.swapchain, &f.width, &f.height)) {
        log::error("SDL_WaitAndAcquireGPUSwapchainTexture failed: {}", SDL_GetError());
        SDL_CancelGPUCommandBuffer(f.cmd);
        f.cmd = nullptr;
        return false;
    }
    if (!f.swapchain) { // minimiert
        SDL_CancelGPUCommandBuffer(f.cmd);
        f.cmd = nullptr;
        return false;
    }
    return true;
}

void GpuDevice::beginMainPass(Frame& f, SDL_FColor clear) {
    SDL_GPUColorTargetInfo target{};
    target.texture = f.swapchain;
    target.clear_color = clear;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    f.pass = SDL_BeginGPURenderPass(f.cmd, &target, 1, nullptr);
}

void GpuDevice::endMainPass(Frame& f) {
    SDL_EndGPURenderPass(f.pass);
    f.pass = nullptr;
}

void GpuDevice::endFrame(Frame& f) {
    SDL_SubmitGPUCommandBuffer(f.cmd);
    f = {};
}

SDL_GPUTextureFormat GpuDevice::swapchainFormat() const {
    return SDL_GetGPUSwapchainTextureFormat(dev_, win_);
}

const char* GpuDevice::driver() const {
    return SDL_GetGPUDeviceDriver(dev_);
}

const char* GpuDevice::deviceName() const {
    // SDL 3.4: der Adaptername steckt in den Device-Properties. Ist die Eigenschaft nicht da (0 als
    // Properties-ID oder das Backend meldet nichts), liefert SDL_GetStringProperty den Vorgabewert.
    return SDL_GetStringProperty(SDL_GetGPUDeviceProperties(dev_), SDL_PROP_GPU_DEVICE_NAME_STRING, "unbekannt");
}

} // namespace anno::gfx
