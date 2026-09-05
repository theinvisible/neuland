#pragma once
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/svg_raster.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace anno::gfx {

using SpriteId = u16;
constexpr SpriteId kInvalidSprite = 0xFFFF;

// Vier Blickvarianten eines Footprint-Sprites fuer die Kartendrehung (Devlog 034): Index = Drehung 0..3.
// Gezeichnete Varianten heissen <name>_r1/_r2/_r3.svg; fehlt eine, springt der Rueckfall ein: r2 = Basis,
// r1/r3 = Basis horizontal gespiegelt (Footprint transponiert, s. iso.h). Spaeter waehlt (Building::rot + Blick) & 3.
struct RotatedSprite {
    SpriteId id[4] = {kInvalidSprite, kInvalidSprite, kInvalidSprite, kInvalidSprite};
    bool mirror[4] = {false, false, false, false};
    SpriteId base() const { return id[0]; }
    bool valid() const { return id[0] != kInvalidSprite; }
    // Gibt es *gezeichnete* Varianten, oder ist alles Rueckfall (Basis/gespiegelt)? Entscheidet, wie viele
    // Drehstufen die Gebaeude-Rotation anbietet (M23.5, game/build_mode.h: buildRotSteps).
    bool drawnViews() const { return id[1] != id[0] || id[2] != id[0] || id[3] != id[0]; }
};

// Verwaltet alle SVG-Sprites: Name -> Datei, pro Scale-Stufe ein Atlas, lazy Rasterisierung mit Disk-Cache.
// Sprite-Namen sind Pfade relativ zu assets/svg ohne Endung, z.B. "tiles/grass".
class SpriteLibrary {
public:
    struct Stats {
        u32 sprites = 0;
        u32 levels = 0;
        u32 rasterized = 0;   // in dieser Session neu gerastert
        u32 cacheHits = 0;    // aus Disk-Cache geladen
    };

    bool init(SDL_GPUDevice* dev, ISvgRasterizer* raster, const std::string& svgRoot);
    void shutdown();

    SpriteId find(std::string_view name) const;
    // Basis + Drehvarianten (<name>_r1.._r3, sonst Rueckfall — s. RotatedSprite). Ungueltig, wenn die Basis fehlt.
    RotatedSprite findRotated(std::string_view name) const;
    const std::string& name(SpriteId id) const { return names_[id]; }

    // Liefert die Region fuer (Sprite, Scale). Rastert bei Bedarf. scale wird auf 1/256 gerundet.
    const SpriteRegion& get(SpriteId id, f32 scale);

    // Alle Atlanten hochladen — vor dem Render-Pass.
    void flush(SDL_GPUCommandBuffer* cmd);

    // Prewarm (M9): rastert EINEN noch fehlenden Sprite der Scale-Stufe (Hauptthread, ~1 ms). false = Stufe komplett.
    // Game ruft das einmal pro Frame fuer die Nachbar-Zoomstufen auf, damit der Stufenwechsel nicht ruckelt.
    bool prewarmStep(f32 scale);

    const Stats& stats() const { return stats_; }
    u32 pageCount(f32 scale);
    bool dumpAtlas(f32 scale, u32 page, const std::string& pngPath);

private:
    struct Level {
        u32 key = 0; // scale * 256
        f32 scale = 1.f;
        SpriteAtlas atlas;
        std::vector<SpriteRegion> regions; // index = SpriteId
    };

    Level& level(f32 scale);
    bool loadCached(SpriteId id, u32 key, Bitmap& bmp) const;
    void storeCached(SpriteId id, u32 key, const Bitmap& bmp) const;
    std::string cacheFile(SpriteId id, u32 key) const;

    SDL_GPUDevice* dev_ = nullptr;
    ISvgRasterizer* raster_ = nullptr;
    std::vector<std::string> names_;
    std::vector<std::string> files_;
    std::vector<u64> fileHash_;
    std::unordered_map<std::string, SpriteId> byName_;
    std::vector<Level> levels_;
    usize lastLevel_ = 0; // Merker fuer level(): innerhalb eines Frames ist scale konstant
    SpriteRegion invalid_{};
    Stats stats_;
};

} // namespace anno::gfx
