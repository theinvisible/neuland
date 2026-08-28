#pragma once
#include "core/math.h"
#include "core/types.h"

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
