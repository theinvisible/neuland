#pragma once
#include "core/types.h"
#include "gfx/atlas.h"

#include <SDL3/SDL_gpu.h>

#include <vector>

namespace anno::gfx {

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
constexpr u32 kGhostOk = rgbaPremul(90, 230, 90, 170);
constexpr u32 kGhostBad = rgbaPremul(240, 70, 70, 170);

// Instanz-Layout, muss zu sprite.vert.hlsl passen (48 Bytes).
struct SpriteInstance {
    f32 x, y, w, h;
    f32 u0, v0, u1, v1;
    u32 color;
    f32 depth;              // nur fuer die Sortierung
    SDL_GPUTexture* texture; // nur fuer die Sortierung / Run-Bildung (8 Bytes)
};
static_assert(sizeof(SpriteInstance) == 48);

// Sammelt Sprites pro Frame, sortiert nach Tiefe, ein Draw-Call pro Textur-Run.
class SpriteBatch {
public:
    bool init(SDL_GPUDevice* dev, SDL_GPUTextureFormat target, u32 capacity = 65536);
    void shutdown();

    void begin();
    // Pixel-Position wird gerundet, Groesse = Region-Groesse.
    void draw(const SpriteRegion& r, f32 x, f32 y, u32 color = kWhite, f32 depth = 0.f);
    void drawRect(const SpriteRegion& r, f32 x, f32 y, f32 w, f32 h, u32 color = kWhite, f32 depth = 0.f);

    // Sortiert + laedt in den Vertex-Buffer. Ausserhalb eines Render-Pass aufrufen.
    void upload(SDL_GPUCommandBuffer* cmd);
    // Zeichnet innerhalb des Render-Pass.
    void render(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, u32 viewportW, u32 viewportH);

    u32 count() const { return static_cast<u32>(sprites_.size()); }
    u32 drawCalls() const { return static_cast<u32>(runs_.size()); }
    u32 dropped() const { return dropped_; }

private:
    struct Run {
        SDL_GPUTexture* texture;
        u32 first, count;
    };

    SDL_GPUDevice* dev_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SDL_GPUBuffer* vbo_ = nullptr;
    SDL_GPUTransferBuffer* tbo_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    u32 capacity_ = 0;
    u32 dropped_ = 0;
    std::vector<SpriteInstance> sprites_;
    std::vector<Run> runs_;
};

} // namespace anno::gfx
