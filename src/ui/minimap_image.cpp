#include "ui/minimap_image.h"

#include <algorithm>

namespace neuland::ui {

namespace {
constexpr usize kClassCount = static_cast<usize>(MinimapClass::Count);
constexpr MinimapRgb kColors[kClassCount] = {
    {27, 63, 110},   // DeepWater
    {46, 111, 168},  // Water
    {217, 197, 138}, // Beach
    {90, 160, 74},   // Grass
    {47, 107, 42},   // Forest
    {138, 138, 138}, // Mountain
    {70, 140, 200},  // River
    {150, 190, 70},  // Field
    {176, 141, 91},  // Road
    {122, 74, 43},   // Building
    {224, 176, 64},  // Kontor
};
static_assert(static_cast<usize>(MinimapClass::Mountain) == static_cast<usize>(sim::Terrain::Mountain), "Terrain-Klassen in sim::Terrain-Reihenfolge");
static_assert(static_cast<usize>(MinimapClass::River) == static_cast<usize>(sim::Terrain::River), "Terrain-Klassen in sim::Terrain-Reihenfolge");
static_assert(sim::kTerrainCount == 7, "minimap_image: Terrain-Tabelle nachziehen");

// Dominanzregel ueber die Zaehler eines Blocks (Kommentar in minimap_image.h).
MinimapClass dominant(const u32 (&count)[kClassCount]) {
    // (1) Gebautes, hoechste Prioritaet zuerst
    for (usize c = kClassCount; c-- > static_cast<usize>(MinimapClass::Field);)
        if (count[c]) return static_cast<MinimapClass>(c);
    // (2) Land: haeufigste Klasse, Gleichstand zur hoeheren Klasse (River > Mountain > Forest > Grass > Beach)
    usize best = kClassCount;
    for (usize c = static_cast<usize>(MinimapClass::Beach); c <= static_cast<usize>(MinimapClass::River); ++c)
        if (count[c] && (best == kClassCount || count[c] >= count[best])) best = c;
    if (best != kClassCount) return static_cast<MinimapClass>(best);
    // (3) Wasser: Gleichstand -> Water
    return count[static_cast<usize>(MinimapClass::Water)] >= count[static_cast<usize>(MinimapClass::DeepWater)] ? MinimapClass::Water
                                                                                                                   : MinimapClass::DeepWater;
}
} // namespace

MinimapRgb minimapColor(MinimapClass c) { return kColors[std::min(static_cast<usize>(c), kClassCount - 1)]; }

i32 minimapBlock(IVec2 worldSize, i32 texSize) {
    const i32 m = std::max(worldSize.x, worldSize.y);
    if (m <= 0 || texSize <= 0) return 1;
    return std::max(1, (m + texSize - 1) / texSize);
}

MinimapClass minimapTileClass(const sim::World& w, sim::BuildingDefs bd, i32 x, i32 y) {
    const sim::Tile& t = w.at(x, y);
    if (t.roadOwner != 0) return MinimapClass::Road; // M19: Strasse ist ein Tile-Byte, kein Gebaeude
    if (const sim::Building* b = w.building(t.building); b && b->def < bd.size()) {
        const sim::BuildingDef& d = bd[b->def];
        if (d.kontor) return MinimapClass::Kontor;
        if (d.field) return MinimapClass::Field;
        return MinimapClass::Building;
    }
    return static_cast<MinimapClass>(std::min(static_cast<usize>(t.terrain), static_cast<usize>(MinimapClass::River)));
}

void minimapClasses(const sim::World& w, sim::BuildingDefs bd, i32 block, MinimapImage& out) {
    block = std::max(1, block);
    out.block = block;
    out.size = {(w.size.x + block - 1) / block, (w.size.y + block - 1) / block};
    if (w.size.x <= 0 || w.size.y <= 0) {
        out.size = {};
        out.cls.clear();
        return;
    }
    out.cls.assign(static_cast<usize>(out.size.x) * static_cast<usize>(out.size.y), MinimapClass::DeepWater);
    if (block == 1) { // Direktabtastung, bitgleich zum alten Bild
        for (i32 y = 0; y < w.size.y; ++y)
            for (i32 x = 0; x < w.size.x; ++x) out.cls[static_cast<usize>(y) * out.size.x + x] = minimapTileClass(w, bd, x, y);
        return;
    }
    for (i32 by = 0; by < out.size.y; ++by)
        for (i32 bx = 0; bx < out.size.x; ++bx) {
            u32 count[kClassCount] = {};
            const i32 x1 = std::min(w.size.x, (bx + 1) * block), y1 = std::min(w.size.y, (by + 1) * block);
            for (i32 y = by * block; y < y1; ++y)
                for (i32 x = bx * block; x < x1; ++x) ++count[static_cast<usize>(minimapTileClass(w, bd, x, y))];
            out.cls[static_cast<usize>(by) * out.size.x + bx] = dominant(count);
        }
}

void minimapPaint(const MinimapImage& img, std::vector<u8>& rgba) {
    const usize n = static_cast<usize>(std::max(0, img.size.x)) * static_cast<usize>(std::max(0, img.size.y));
    rgba.resize(n * 4);
    for (usize i = 0; i < n && i < img.cls.size(); ++i) {
        const MinimapRgb c = minimapColor(img.cls[i]);
        rgba[i * 4 + 0] = c.r;
        rgba[i * 4 + 1] = c.g;
        rgba[i * 4 + 2] = c.b;
        rgba[i * 4 + 3] = 255;
    }
}

} // namespace neuland::ui
