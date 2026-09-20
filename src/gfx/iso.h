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
// Kartendrehung (Devlog 034): alle Funktionen hier rechnen in *View*-Tiles (ViewRot::toView/toViewRect); bei
// ungerader Drehung ist der Footprint transponiert (h x w). Horizontal gespiegelt hat der Basis-Sprite seine
// untere Ecke bei (w+h)*32 - w*32 = h*32 — genau die Konvention des transponierten Footprints. Deshalb reicht
// fuer 90/270 Grad das Spiegeln (footprint_draw.h `mirror`), fuer 180 Grad der Basis-Sprite selbst, wenn
// keine gezeichnete Variante <name>_r1/_r2/_r3.svg vorliegt (SpriteLibrary::findRotated).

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

// --- Kartendrehung in 90-Grad-Schritten (Devlog 034) ------------------------------------------------
// Reiner Ansichtszustand: die Sim kennt nur Welt-Tiles, gezeichnet wird in View-Tiles. Die Abbildung ist eine
// Drehung des Tile-Gitters um die Kartenmitte, damit View-Koordinaten in [0, viewSize) bleiben (Culling-Clamp)
// und ganzzahlige Tile-Ecken ganzzahlig bleiben (Pixelgenauigkeit, s. kZoomScales). r=1 heisst: Welt +x zeigt
// statt nach rechts-unten nach rechts-oben — die Kamera ist im Uhrzeigersinn um die Karte gewandert.
//   r=1: (x,y) -> (y, W-1-x)     r=2: (W-1-x, H-1-y)     r=3: (H-1-y, x)      (kontinuierlich mit W/H statt W-1/H-1)
struct ViewRot {
    int r = 0;    // 0..3
    IVec2 size{}; // Kartengroesse in Welt-Tiles

    constexpr IVec2 viewSize() const { return (r & 1) ? IVec2{size.y, size.x} : size; }

    constexpr IVec2 toView(IVec2 t) const {
        switch (r & 3) {
        case 1: return {t.y, size.x - 1 - t.x};
        case 2: return {size.x - 1 - t.x, size.y - 1 - t.y};
        case 3: return {size.y - 1 - t.y, t.x};
        default: return t;
        }
    }
    constexpr IVec2 fromView(IVec2 v) const {
        switch (r & 3) {
        case 1: return {size.x - 1 - v.y, v.x};
        case 2: return {size.x - 1 - v.x, size.y - 1 - v.y};
        case 3: return {v.y, size.y - 1 - v.x};
        default: return v;
        }
    }
    constexpr Vec2 toViewF(Vec2 t) const {
        const f32 W = static_cast<f32>(size.x), H = static_cast<f32>(size.y);
        switch (r & 3) {
        case 1: return {t.y, W - t.x};
        case 2: return {W - t.x, H - t.y};
        case 3: return {H - t.y, t.x};
        default: return t;
        }
    }
    constexpr Vec2 fromViewF(Vec2 v) const {
        const f32 W = static_cast<f32>(size.x), H = static_cast<f32>(size.y);
        switch (r & 3) {
        case 1: return {W - v.y, v.x};
        case 2: return {W - v.x, H - v.y};
        case 3: return {v.y, H - v.x};
        default: return v;
        }
    }
    // Richtungen (Nachbarn, Strassenarme, Schaumkanten): nur der lineare Teil.
    constexpr IVec2 rotDir(IVec2 d) const { return rotQuarter(d, r); }

    // Footprint (origin oben-links, fp = w x h) -> View-Footprint: Bounding-Box der beiden Eck-Tiles, bei
    // ungeradem r ist fp transponiert. Die Tile-Menge bleibt dieselbe (Test "drehung: toViewRect ...").
    struct Rect2 {
        IVec2 origin, fp;
    };
    constexpr Rect2 toViewRect(IVec2 origin, IVec2 fp) const {
        const IVec2 a = toView(origin), b = toView(origin + fp - IVec2{1, 1});
        const IVec2 o{std::min(a.x, b.x), std::min(a.y, b.y)};
        return {o, (r & 1) ? IVec2{fp.y, fp.x} : fp};
    }
    constexpr IRect toViewRect(IRect w) const {
        const Rect2 v = toViewRect({w.x, w.y}, {w.w, w.h});
        return {v.origin.x, v.origin.y, v.fp.x, v.fp.y};
    }
    // View-Bereich -> Welt-Bereich (Karren-Culling, Ton). Inverse von toViewRect(IRect).
    constexpr IRect fromViewRect(IRect v) const {
        const IVec2 a = fromView({v.x, v.y}), b = fromView({v.x + v.w - 1, v.y + v.h - 1});
        const IVec2 o{std::min(a.x, b.x), std::min(a.y, b.y)};
        return {o.x, o.y, (r & 1) ? v.h : v.w, (r & 1) ? v.w : v.h};
    }
    // Schiffs-Heading (sim/pathfind.h kDir8: 0 = +x, dann 45-Grad-Schritte im Uhrzeigersinn) -> Sprite-Index in der
    // gedrehten Ansicht. Eine Vierteldrehung der Tile-Achsen sind zwei Indexschritte; der Test prueft das gegen kDir8.
    constexpr int heading8(int h) const { return (h + 8 - 2 * (r & 3)) & 7; }
    // Dasselbe fuer 4 Richtungen (kDir8-Index / 2: 0 = +x, dann im Uhrzeigersinn) — Karren und Laeufer laufen
    // auf 4-verbundenen Strassen, ihre Richtung ist immer achsenparallel. Eine Vierteldrehung der Tile-Achsen
    // ist hier *ein* Indexschritt statt zweier; der Test prueft das gegen kDir8.
    constexpr int heading4(int d) const { return (d + 4 - (r & 3)) & 3; }
};

struct Camera {
    Vec2 center;        // Welt-Pixel, auf den die Bildschirmmitte zeigt
    int zoomLevel = kDefaultZoomLevel; // Index in kZoomScales
    f32 dpiScale = 1.f; // OS-Display-Skalierung
    int rot = 0;        // Kartendrehung 0..3 (ViewRot::r), gespeichert wie zoomLevel (SaveMeta::camRot)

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

// Ganzzahlige Division mit Rundung nach unten/oben (b > 0), auch fuer negatives a: -7/2 -> -4 bzw. -3.
constexpr i32 floorDiv(i32 a, i32 b) {
    const i32 q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}
constexpr i32 ceilDiv(i32 a, i32 b) { return -floorDiv(-a, b); }

// Exakter Sichtbereich der Kachelschleife (M23.3, Devlog 050). Kachel (vx,vy) in View-Koordinaten: u = vx - vy,
// v = vx + vy, Rauten-Oberkante top = org + (A*u, B*v) mit A = 32*s (= Kachelhoehe = halbe Kachelbreite), B = 16*s.
// Ein Sprite (w,h) mit Anker Rauten-Unterkante beruehrt den Bildschirm genau dann, wenn
//     top.x in [A - w, vw + A]   und   top.y in [-A, vh - A + h]
// (der Kachel-Cull aus game.cpp, nach top aufgeloest: links haengt an w, unten an h, rechts und oben an nichts).
// Mit den groessten Massen (maxW, maxH) ist das ein Rechteck in (u,v) — ein um 45 Grad gedrehtes Band im
// (vx,vy)-Gitter, dessen Zeilenintervall geschlossen dasteht. Untere Grenzen ceil, obere floor — das ist die
// Kachelmenge, die der Cull durchlaesst, genau. Ein Epsilon rundet nur dann nach aussen, wenn der Quotient auf
// einer Ganzzahl steht: bei Zoom x DPI in Viertelschritten sind A, B ganzzahlig und alle Quotienten exakt (Test
// prueft "genau dann, wenn"), bei krummer DPI kann die Division um ein ulp danebenliegen — dann lieber eine Kachel
// zu viel, die der Kachel-Cull verwirft, als eine sichtbare zu wenig.
struct ViewBand {
    i32 u0, u1, v0, v1; // inklusive; leer, wenn u1 < u0 oder v1 < v0
};
inline ViewBand visibleBand(f32 scale, Vec2 org, f32 vw, f32 vh, f32 maxW, f32 maxH) {
    const f32 A = static_cast<f32>(kTileH) * scale, B = A * 0.5f;
    constexpr f32 eps = 1e-4f; // kleiner als jeder echte Abstand 1/A zur naechsten Ganzzahl (A <= 192)
    return {static_cast<i32>(std::ceil((A - maxW - org.x) / A - eps)), static_cast<i32>(std::floor((vw + A - org.x) / A + eps)),
            static_cast<i32>(std::ceil((-A - org.y) / B - eps)), static_cast<i32>(std::floor((vh - A + maxH - org.y) / B + eps))};
}
// Zeilen vy (inklusive) mit Kacheln im Band: 2*vy = v - u liegt in [v0 - u1, v1 - u0].
constexpr IVec2 bandRows(const ViewBand& b) { return {ceilDiv(b.v0 - b.u1, 2), floorDiv(b.v1 - b.u0, 2)}; }
// Spalten vx (inklusive) der Zeile vy: vx = vy + u und vx = v - vy, beide Fenster geschnitten. Leer, wenn .y < .x.
// Der Aufrufer klemmt auf [0, viewSize) — der Klemm-Schritt ist tragend (Devlog 034).
constexpr IVec2 rowSpan(const ViewBand& b, i32 vy) {
    return {std::max(vy + b.u0, b.v0 - vy), std::min(vy + b.u1, b.v1 - vy)};
}

} // namespace anno::gfx
