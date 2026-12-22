#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/atlas.h"
#include "sim/buildings.h"
#include "sim/world.h"
#include "ui/minimap_image.h"

#include <SDL3/SDL_gpu.h>

namespace neuland {

// Minimap-Basisbild (M9): Terrain, Gebaeude, Kontor in einem eigenen kleinen SpriteAtlas; wird alle paar Sekunden
// aus der World neu gebaut (Terrain aendert sich durch Wald pflanzen/roden und Bauen auf Wald). Schiffe, Kamera-Rahmen und Routen
// zeichnet das HUD pro Frame darueber (game_hud.cpp).
//
// Seit M18 passt jede Kartengroesse: das Bild ist hoechstens kTex Bildpunkte je Achse, ein Bildpunkt fasst
// block x block Tiles (ui/minimap_image.h, Dominanzregel). `size()` bleibt die **Weltgroesse in Tiles** — das HUD
// rechnet Klick, Kamera-Raute und Marker in Tile-Koordinaten dagegen (ui::tileToMinimap) und muss nichts wissen.
class Minimap {
public:
    static constexpr u32 kTex = 256;

    bool init(SDL_GPUDevice* dev);
    void shutdown();
    void rebuild(const sim::World& w, sim::BuildingDefs bd, u32 warmGoods); // warmGoods: ui::minimapClasses
    const gfx::SpriteRegion& region() const { return region_; }
    IVec2 size() const { return size_; }
    i32 block() const { return img_.block; }
    void flush(SDL_GPUCommandBuffer* cmd) { atlas_.flush(cmd); }

private:
    SDL_GPUDevice* dev_ = nullptr;
    gfx::SpriteAtlas atlas_;
    gfx::SpriteRegion region_{};
    gfx::Bitmap bmp_;
    ui::MinimapImage img_;
    IVec2 size_{};
};

} // namespace neuland
