#pragma once
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/sprite_sort.h"

#include <SDL3/SDL_gpu.h>

#include <cmath>
#include <vector>

namespace neuland::gfx {

constexpr u32 rgba(u8 r, u8 g, u8 b, u8 a = 255) {
    return static_cast<u32>(r) | (static_cast<u32>(g) << 8) | (static_cast<u32>(b) << 16) | (static_cast<u32>(a) << 24);
}
constexpr u32 kWhite = rgba(255, 255, 255);

// Tint fuer halbtransparente Overlays: der Shader multipliziert die premultiplied Textur mit dem Tint
// (sprite.frag.hlsl), Blend ist ONE / ONE_MINUS_SRC_ALPHA — RGB muss deshalb mit A vormultipliziert
// sein, sonst wird das Overlay ueberhell.
constexpr u32 rgbaPremul(u8 r, u8 g, u8 b, u8 a) {
    return rgba(static_cast<u8>(r * a / 255), static_cast<u8>(g * a / 255), static_cast<u8>(b * a / 255), a);
}
// Instanz-Layout, muss zu sprite.vert.hlsl passen: genau das liest der Shader (rect, uv, color), Pitch = sizeof.
// Bis M23.1 hing hier noch depth/texture/clip/flags dran (56 Bytes), die der Shader nie sah — heute liegen die in
// SpriteMeta, sortiert wird ueber {Schluessel, Index} (gfx/sprite_sort.h), und nur diese 36 Bytes wandern zur GPU.
struct SpriteGpu {
    f32 x, y, w, h;
    f32 u0, v0, u1, v1;
    u32 color;
};
static_assert(sizeof(SpriteGpu) == 36);

// CPU-seitiger Rest je Sprite: nur fuer die Run-Bildung nach dem Sortieren.
struct SpriteMeta {
    SDL_GPUTexture* texture; // Run-Grenze (8 Bytes)
    u32 clip;                // Index in die Clip-Liste des Frames, 0 = kein Clip (Scissor, HUD-Scrollbereiche)
};

// Sammelt Sprites pro Frame, sortiert nach Tiefe, ein Draw-Call pro (Textur, Clip)-Run. Seit Devlog 054 zeichnet er
// nur noch das HUD (und die Status-Icons ueber der 3D-Szene): die Welt-Pipelines fuer Wasser und Auswahl-Kontur
// sind mit dem Sprite-Renderer entfallen.
class SpriteBatch {
public:
    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat target, u32 capacity = 65536);
    void shutdown();

    void begin();
    // Pixel-Position wird gerundet, Groesse = Region-Groesse. Beide inline: das HUD ruft sie tausendfach je Frame.
    void draw(const SpriteRegion& r, f32 x, f32 y, u32 color = kWhite, f32 depth = 0.f) {
        drawRect(r, x, y, static_cast<f32>(r.w), static_cast<f32>(r.h), color, depth);
    }
    void drawRect(const SpriteRegion& r, f32 x, f32 y, f32 w, f32 h, u32 color = kWhite, f32 depth = 0.f);

    // Clip-Stack (Scissor in Framebuffer-px): alle folgenden Sprites werden auf das Rechteck beschnitten
    // (Schnitt mit dem aktuellen Clip); komplett ausserhalb liegende Sprites werden verworfen (Scrollbereiche).
    void pushClip(IRect r);
    void popClip();

    // Sortiert + laedt in den Vertex-Buffer. Ausserhalb eines Render-Pass aufrufen.
    void upload(SDL_GPUCommandBuffer* cmd);
    // Zeichnet innerhalb des Render-Pass.
    void render(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 viewportW, u32 viewportH);

    u32 count() const { return static_cast<u32>(gpu_.size()); }
    u32 drawCalls() const { return static_cast<u32>(runs_.size()); }
    u32 dropped() const { return dropped_; }
    // Reine Sortierzeit (Radix) aus dem letzten upload() in ms (F1-Panel): waechst mit der Sprite-Zahl, nicht mit der Karte.
    f64 sortMs() const { return sortMs_; }
    // Ganzes upload() in ms: Sortieren + Sammeln in den Transfer-Buffer + Copy-Pass anmelden (F1-Panel, roh je Frame).
    f64 uploadMs() const { return uploadMs_; }

private:
    struct Run {
        SDL_GPUTexture* texture;
        u32 clip;
        u32 first, count;
    };
    SDL_GPUGraphicsPipeline* makePipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, SDL_GPUTextureFormat target);
    std::vector<IRect> clips_;    // Index 0 = kein Clip
    std::vector<u32> clipStack_;  // aktueller Clip = back()

    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SDL_GPUBuffer* vbo_ = nullptr;
    SDL_GPUTransferBuffer* tbo_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    u32 capacity_ = 0;
    u32 dropped_ = 0;
    f64 sortMs_ = 0.0;
    f64 uploadMs_ = 0.0;
    // Drei Spalten je Sprite in Einfuegereihenfolge; sortiert wird nur items_ (8 Bytes je Eintrag), gesammelt wird
    // gpu_ ueber den sortierten Index direkt in den gemappten Transfer-Buffer (M23.1). Alle auf capacity reserviert,
    // scratch_ ist der zweite Radix-Puffer — nach dem Aufwaermen keine Allokation je Frame.
    std::vector<SpriteGpu> gpu_;
    std::vector<SpriteMeta> meta_;
    std::vector<SortItem> items_, scratch_;
    std::vector<Run> runs_;
};

inline void SpriteBatch::drawRect(const SpriteRegion& r, f32 x, f32 y, f32 w, f32 h, u32 color, f32 depth) {
    if (!r.valid()) return;
    const u32 clip = clipStack_.back();
    if (clip != 0) { // komplett ausserhalb des Clips -> weg
        const IRect& c = clips_[clip];
        if (c.w <= 0 || c.h <= 0 || x >= static_cast<f32>(c.right()) || y >= static_cast<f32>(c.bottom()) || x + w <= static_cast<f32>(c.x) ||
            y + h <= static_cast<f32>(c.y))
            return;
    }
    if (gpu_.size() >= capacity_) {
        ++dropped_;
        return;
    }
    const u32 idx = static_cast<u32>(gpu_.size());
    gpu_.push_back(SpriteGpu{std::round(x), std::round(y), w, h, r.u0, r.v0, r.u1, r.v1, color});
    meta_.push_back(SpriteMeta{r.texture, clip});
    items_.push_back(SortItem{depthKey(depth), idx}); // Schluessel gleich hier: drei ALU-Ops statt eines Extra-Passes
}

} // namespace neuland::gfx
