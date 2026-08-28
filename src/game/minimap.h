#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/atlas.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <SDL3/SDL_gpu.h>

namespace anno {

// Minimap-Basisbild (M9): 1 Pixel je Tile (Terrain, Gebaeude, Kontor) in einem eigenen kleinen SpriteAtlas; wird
// alle paar Sekunden aus der World neu gebaut (Terrain aendert sich nur durch Wald pflanzen). Schiffe, Kamera-Rahmen
// und Routen zeichnet das HUD pro Frame darueber (game_hud.cpp).
class Minimap {
public:
    bool init(SDL_GPUDevice* dev);
    void shutdown();
    void rebuild(const sim::World& w, sim::BuildingDefs bd);
    const gfx::SpriteRegion& region() const { return region_; }
    IVec2 size() const { return size_; }
    void flush(SDL_GPUCommandBuffer* cmd) { atlas_.flush(cmd); }

private:
    gfx::SpriteAtlas atlas_;
    gfx::SpriteRegion region_{};
    gfx::Bitmap bmp_;
    IVec2 size_{};
};

} // namespace anno
