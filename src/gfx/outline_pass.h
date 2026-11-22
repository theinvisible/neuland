#pragma once
#include "core/types.h"

#include <SDL3/SDL_gpu.h>

// Auswahl-Kontur der 3D-Szene (Devlog 055). Zwei Schritte je Frame, in dem etwas markiert ist:
//   1. Maske: die markierten Modell-Instanzen in eine bildschirmgrosse Textur zeichnen (gfx::MeshRenderer::
//      drawModelsMask), ohne Tiefentest.
//   2. Im Haupt-Pass, vor dem HUD: ein Dreieck ueber den Bildschirm, das dort Farbe setzt, wo die Maske in der Naehe
//      gesetzt ist, am Pixel selbst aber nicht (shaders/outline.frag.hlsl) — ein Ring ausserhalb der Silhouette.
// Die Kontur umlaeuft die ganze Form, auch hinter Baeumen: sie soll zeigen, *was* gewaehlt ist, nicht was man sieht.
namespace neuland::gfx {

class OutlinePass {
public:
    // Format der Maske. Gelesen wird nur der Alphakanal; RGBA8, weil jedes Backend es als Farbziel und Sampler kann.
    static constexpr SDL_GPUTextureFormat kMaskFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat swapchainFormat);
    void shutdown();

    // Masken-Pass oeffnen (geloescht auf 0). Legt die Textur bei Bedarf in der Groesse w x h neu an.
    // nullptr = nicht moeglich; dann gibt es in diesem Frame keine Kontur.
    SDL_GPURenderPass* beginMask(SDL_GPUCommandBuffer* cmd, u32 w, u32 h);
    void endMask(SDL_GPURenderPass* pass);
    // Hat dieser Frame eine Maske? Dann composite() im Haupt-Pass rufen.
    bool pending() const { return pending_; }
    // Zeichnet den Ring in den laufenden Pass. `color` vormultipliziert (R | G<<8 | B<<16 | A<<24), `radiusPx` =
    // Breite des Rings. Setzt pending() zurueck.
    void composite(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 color, f32 radiusPx);

private:
    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* mask_ = nullptr;
    u32 w_ = 0, h_ = 0;
    bool pending_ = false;
};

} // namespace neuland::gfx
