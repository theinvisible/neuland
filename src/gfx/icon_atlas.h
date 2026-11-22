#pragma once
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/math3d.h"

#include <SDL3/SDL_gpu.h>

// Vorschaubilder der 3D-Modelle fuer das HUD (Devlog 054): eine Textur aus gleich grossen Zellen, in die je Modell
// einmal gezeichnet wird — beim Start und nach "Modelle neu laden". Das Bau-Menue zeigt damit dasselbe Modell, das
// in der Welt steht; bis dahin waren die Kacheln eigene SVG-Bilder.
//
// Die Zellen werden mit denselben Pipelines gezeichnet wie die Szene (gfx::MeshRenderer), deshalb haben die Ziele
// deren Farbformat und Sample-Zahl. Der Hintergrund ist durchsichtig; das Aufloesen des MSAA mittelt Farbe und
// Alpha gemeinsam, das Ergebnis ist also vormultipliziert — genau, was der Sprite-Batch erwartet.
namespace neuland::gfx {

class IconAtlas {
public:
    static constexpr u32 kCellPx = 128; // Zweierpotenz: bis Mip-Stufe 5 bleiben die Zellgrenzen exakt
    static constexpr u32 kCols = 8;
    static constexpr u32 kMipLevels = 6; // 128 -> 4 px je Zelle; darunter liefen Nachbarzellen ineinander

    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples);
    void shutdown();

    // Platz fuer `cells` Bilder schaffen (legt die Texturen bei Bedarf neu an). false = nicht anlegbar.
    bool resize(u32 cells);
    u32 cells() const { return cells_; }
    // Ausschnitt einer Zelle fuer den Sprite-Batch; ungueltig, solange noch nichts gezeichnet wurde.
    SpriteRegion region(u32 cell) const;

    // Ein Pass ueber die ganze Textur, geloescht auf durchsichtig. Ausserhalb jedes anderen Passes.
    SDL_GPURenderPass* begin(SDL_GPUCommandBuffer* cmd);
    void setCell(SDL_GPURenderPass* pass, u32 cell); // Viewport und Scissor auf die Zelle
    void end(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass); // schliesst den Pass und rechnet die Mip-Stufen

private:
    void release();
    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUTextureFormat color_ = SDL_GPU_TEXTUREFORMAT_INVALID, depth_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUSampleCount samples_ = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture* tex_ = nullptr;   // das Ergebnis, gesampelt vom Sprite-Batch
    SDL_GPUTexture* msaa_ = nullptr;  // nur bei samples_ > 1
    SDL_GPUTexture* depthTex_ = nullptr;
    u32 cells_ = 0, rows_ = 0;
    bool drawn_ = false;
};

// Blick auf einen Quader [lo, hi] fuer ein Vorschaubild: Parallelprojektion aus der Richtung der frueheren
// Iso-Ansicht (von +x/+z, also auf die Tuer), so eng gefasst, dass der Quader die quadratische Zelle fuellt.
// `eye` liefert die Augposition dazu (der Shader braucht sie fuer die Beleuchtung).
Mat4 iconViewProj(Vec3 lo, Vec3 hi, Vec3& eye);

} // namespace neuland::gfx
