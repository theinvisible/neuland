#pragma once
#include "core/math.h"
#include "core/types.h"

#include <algorithm>
#include <cmath>

// Iso-Geometrie und Kamera. "Welt-Pixel" = Pixel bei Scale 1.0 (Basis-Tile 64x32).
namespace anno::gfx {

constexpr i32 kTileW = 64;
constexpr i32 kTileH = 32;
// Zoomstufen muessen Vielfache von 0.25 sein, damit Tile-Groessen (64x32) und -Positionen (Vielfache von
// 32/16 Welt-Pixel) bei allen DPI-Skalierungen (1.0 / 1.25 / 1.5 / 1.75 / 2.0) ganzzahlig bleiben — sonst Naehte.
constexpr f32 kZoomScales[] = {0.5f, 0.75f, 1.f, 1.25f, 1.5f, 2.f, 2.5f, 3.f};
constexpr int kZoomLevels = static_cast<int>(sizeof(kZoomScales) / sizeof(kZoomScales[0]));
constexpr int kDefaultZoomLevel = 2; // 1.0

// Tile-Koordinate (Ecke / Mitte, je nach Eingabe) -> Welt-Pixel. Ergebnis ist der obere Punkt der Raute
// fuer ganzzahlige (tx, ty); die Rauten-Bounding-Box beginnt bei x - kTileW/2.
constexpr Vec2 tileToWorld(f32 tx, f32 ty) {
    return {(tx - ty) * (kTileW / 2), (tx + ty) * (kTileH / 2)};
}

// Welt-Pixel -> kontinuierliche Tile-Koordinate. floor() ergibt das Tile, in dessen Raute der Punkt liegt.
constexpr Vec2 worldToTile(Vec2 w) {
    const f32 a = w.x / (kTileW / 2);
    const f32 b = w.y / (kTileH / 2);
    return {(a + b) * 0.5f, (b - a) * 0.5f};
}

// --- Mehr-Tile-Footprints (Gebaeude w x h Tiles, origin = oben-links) -------------------------------
// Sprite-Konvention: viewBox "0 0 (w+h)*32 H" (H Vielfaches von 16), Boden-Raute buendig unten, ihre
// untere Ecke bei x = w*32. Der Sprite wird an footprintAnchor() (untere Rauten-Ecke) verankert und in
// (w+h) Streifen von 32 Welt-Pixeln gezeichnet, jeder mit eigener Sortiertiefe — nur so sortieren hohe
// Nachbar-Tiles (Wald/Berg) an den Flanken korrekt vor/hinter dem Gebaeude.

// Untere Ecke der Footprint-Raute in Welt-Pixeln (= Rauten-Unterkante von Tile (ox+w-1, oy+h-1)).
constexpr Vec2 footprintAnchor(IVec2 origin, IVec2 fp) {
    return {static_cast<f32>((origin.x - origin.y + fp.x - fp.y) * (kTileW / 2)),
            static_cast<f32>((origin.x + origin.y + fp.x + fp.y - 2) * (kTileH / 2) + kTileH)};
}
// Linker Rand der Footprint-Raute (Welt-Pixel).
constexpr f32 footprintLeft(IVec2 origin, IVec2 fp) { return footprintAnchor(origin, fp).x - static_cast<f32>(fp.x * (kTileW / 2)); }
constexpr int footprintStrips(IVec2 fp) { return fp.x + fp.y; }

// Sortiertiefe fuer Streifen k (Welt-x in [left + k*32, left + (k+1)*32)). Der Streifen liegt zwischen den
// Mitten der Tile-Spalten c = tx - ty = (ox-oy-h)+k und c+1; Tiefe = groesste Tile-Summe (tx+ty) der
// Footprint-Tiles in diesen Spalten + 0.5 (nach dem Terrain-Tile gleicher Summe, vor allem davor).
constexpr f32 footprintStripDepth(IVec2 origin, IVec2 fp, int k) {
    const i32 c0 = origin.x - origin.y - fp.y + k;
    i32 best = 0;
    bool found = false;
    for (i32 c = c0; c <= c0 + 1; ++c) {
        // Footprint-Tile (ox+dx, oy+dy) liegt in Spalte c, wenn dx - dy == c - (ox - oy) =: d.
        const i32 d = c - (origin.x - origin.y);
        const i32 dyMax = std::min(fp.y - 1, fp.x - 1 - d);
        const i32 dyMin = std::max(0, -d);
        if (dyMax < dyMin) continue;
        const i32 sum = origin.x + origin.y + (dyMax + d) + dyMax; // groesstes dx+dy in dieser Spalte
        if (!found || sum > best) best = sum;
        found = true;
    }
    return static_cast<f32>(best) + 0.5f;
}

// Sortiertiefe eines 1x1-Tiles (hohes Terrain wie Wald/Berg: ohne Offset; Gebaeude darauf: +0.5).
constexpr f32 tileDepth(IVec2 t) { return static_cast<f32>(t.x + t.y); }

// Boden-Layer: flache Sprites (64x32 Terrain, Strassen) verdecken nie etwas und liegen vor allem anderen
// im Sort — so kann kein Karren/Schiff hinter einer flachen Kachel "klippen".
constexpr f32 kGroundDepth = -1e5f;
constexpr f32 kWaterDepth = kGroundDepth - 0.5f; // Wasser-Kacheln: eigenes Band -> ein Run mit der Wasser-Pipeline (M9)
constexpr f32 kFoamDepth = kGroundDepth + 0.25f;  // Kuestenschaum: ueber dem Land, unter Strassen (kRoadDepth = +0.5)
constexpr f32 kRoadDepth = kGroundDepth + 0.5f;

// Flaechen-Overlay (Radius-Anzeige) auf Tile t: nach Boden und Strassen, vor dem hohen Terrain-Tile gleicher
// Summe (tx+ty) und vor allen Gebaeude-Streifen (>= Summe + 0.5). Die flache Raute des vorderen Nachbarn
// ueberlappt Baum/Gebaeude am Bildschirm nicht — das Overlay liegt damit "auf dem Boden" unter allem.
constexpr f32 overlayDepth(IVec2 t) { return tileDepth(t) - 0.25f; }

// Tiefe einer bewegten Einheit an kontinuierlicher Tile-Position (Fuss = tileToWorld(pos)):
// tileDepth(floor) + 0.25 + 0.25*(fx+fy) in [s+0.25, s+0.75] — hinter Gebaeude-Streifen mit Summe s+1 (>= s+1.5),
// vor Streifen mit Summe s-1 (<= s-0.5); seitliche Streifen (s+0.5) genau dann davor, wenn die Einheit in der
// vorderen Tile-Haelfte steht.
inline f32 entityDepth(Vec2 pos) {
    const f32 fx = pos.x - std::floor(pos.x), fy = pos.y - std::floor(pos.y);
    return std::floor(pos.x) + std::floor(pos.y) + 0.25f + 0.25f * (fx + fy);
}

struct Camera {
    Vec2 center;        // Welt-Pixel, auf den die Bildschirmmitte zeigt
    int zoomLevel = kDefaultZoomLevel; // Index in kZoomScales
    f32 dpiScale = 1.f; // OS-Display-Skalierung

    f32 zoom() const { return kZoomScales[zoomLevel]; }
    f32 scale() const { return zoom() * dpiScale; } // Welt-Pixel -> Bildschirm-Pixel

    // Bildschirm-Ursprung der Welt (ganzzahlig, damit alle Tiles pixelgenau liegen).
    Vec2 origin(u32 viewportW, u32 viewportH) const {
        const f32 s = scale();
        return {std::round(static_cast<f32>(viewportW) * 0.5f - center.x * s),
                std::round(static_cast<f32>(viewportH) * 0.5f - center.y * s)};
    }
    Vec2 worldToScreen(Vec2 w, Vec2 org) const { return org + w * scale(); }
    Vec2 screenToWorld(Vec2 s, Vec2 org) const { return (s - org) / scale(); }

    // Zoomt so, dass der Welt-Punkt unter screenPos stehen bleibt.
    void zoomAt(int newLevel, Vec2 screenPos, u32 viewportW, u32 viewportH) {
        if (newLevel < 0 || newLevel >= kZoomLevels || newLevel == zoomLevel) return;
        const Vec2 before = screenToWorld(screenPos, origin(viewportW, viewportH));
        zoomLevel = newLevel;
        const Vec2 after = screenToWorld(screenPos, origin(viewportW, viewportH));
        center += before - after;
    }
};

} // namespace anno::gfx
