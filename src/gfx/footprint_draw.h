#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace anno::gfx {

// Bildschirm-Rechteck eines Footprint-Sprites (fuer Culling): links/oben + Region-Groesse.
inline Rect footprintScreenRect(const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 origin, IVec2 fp) {
    const Vec2 anchor = cam.worldToScreen(footprintAnchor(origin, fp), org);
    const f32 left = anchor.x - static_cast<f32>(fp.x * (kTileW / 2)) * cam.scale();
    return {left, anchor.y - static_cast<f32>(r.h), static_cast<f32>(r.w), static_cast<f32>(r.h)};
}

// Quellbereich [px0, px1) des Ziel-Streifens k von n bei Breite w; gespiegelt liest Streifen k den Quell-Streifen
// n-1-k. Die Restbreite (w nicht durch n teilbar) haengt immer am letzten *Quell*-Streifen.
struct StripSpan {
    u32 px0, px1;
};
constexpr StripSpan footprintStripSpan(u32 w, int n, int k, bool mirror) {
    const int src = mirror ? n - 1 - k : k;
    const u32 stripPx = w / static_cast<u32>(n); // exakt: Breite = n * 32 * scale, scale Vielfaches von 1/16
    const u32 px0 = static_cast<u32>(src) * stripPx;
    return {px0, src == n - 1 ? w : px0 + stripPx};
}
// Ziel-x (relativ zum Sprite-Rechteck) des Quellbereichs [px0, px1): gespiegelt liegt er bei w - px1.
constexpr u32 footprintStripDst(u32 w, StripSpan s, bool mirror) { return mirror ? w - s.px1 : s.px0; }

// Umkehrung von footprintStripSpan/footprintStripDst: welcher *Ziel*-Streifen deckt das Ziel-Pixel dx, und
// welches Quell-Pixel der Region liegt dort? Die Ziel->Quell-Abbildung ist streifenunabhaengig — gespiegelt
// liest Ziel-Streifen k den Quell-Streifen n-1-k und liegt bei w - px1; eingesetzt bleibt fuer jedes k genau
// px = w - 1 - dx. Die Restbreite haengt am letzten Quell-Streifen, gespiegelt also am ersten Ziel-Streifen,
// weshalb die Ziel-Offsets dort um rem verschoben sind — der min() faengt genau das ab.
struct StripHit {
    int strip;
    u32 px;
};
constexpr StripHit footprintStripAt(u32 w, int n, u32 dx, bool mirror) {
    if (n <= 0 || dx >= w) return {0, 0};
    const u32 stripPx = w / static_cast<u32>(n);
    if (stripPx == 0) return {0, 0}; // Sprite schmaler als seine Streifenzahl: kann nur eine leere Region sein
    const u32 px = mirror ? w - 1 - dx : dx;
    const auto src = static_cast<int>(std::min<u32>(px / stripPx, static_cast<u32>(n - 1)));
    return {mirror ? n - 1 - src : src, px};
}

// Zeichnet einen Mehr-Tile-Sprite (Konvention siehe iso.h) in (w+h) Streifen mit eigener Tiefe.
// depthOverride >= 0 zeichnet alle Streifen mit dieser Tiefe (Ghost).
// mirror spiegelt horizontal (Kartendrehung 90/270 Grad ohne gezeichnete Variante): Streifen in umgekehrter
// Reihenfolge, u0/u1 getauscht — der Shader lerpt uv.xy -> uv.zw, der Tausch kostet nichts. origin/fp sind
// View-Koordinaten (bei ungerader Drehung ist fp transponiert), die Tiefe gilt fuer den *Ziel*-Streifen.
inline void drawFootprint(SpriteBatch& batch, const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 origin, IVec2 fp,
                          u32 color = kWhite, f32 depthOverride = -1.f, bool mirror = false) {
    if (!r.valid()) return;
    const Rect rc = footprintScreenRect(r, cam, org, origin, fp);
    // Einmal runden, dann ganzzahlige Streifen-Offsets addieren — nicht je Streifen runden lassen: std::round
    // ist "half away from zero", fuer rc.x == -0.5 gilt round(rc.x + dst) != round(rc.x) + dst und zwischen
    // Streifen 0 und 1 klaffte ein Pixel. footprintHitTest rundet genauso, sonst driften Bild und Treffer.
    const f32 x0 = std::round(rc.x), y0 = std::round(rc.y);
    const int n = footprintStrips(fp);
    for (int k = 0; k < n; ++k) {
        const StripSpan sp = footprintStripSpan(r.w, n, k, mirror);
        SpriteRegion s = sliceX(r, sp.px0, sp.px1);
        if (mirror) std::swap(s.u0, s.u1);
        const f32 depth = depthOverride >= 0 ? depthOverride : footprintStripDepth(origin, fp, k);
        batch.drawRect(s, x0 + static_cast<f32>(footprintStripDst(r.w, sp, mirror)), y0, static_cast<f32>(sp.px1 - sp.px0), rc.h,
                       color, depth);
    }
}

// Treffertest gegen die gezeichnete Silhouette: welcher Streifen deckt den Bildschirmpunkt, und welches Pixel
// der Region liegt dort? Die Alpha-Abfrage bleibt draussen (der Atlas gehoert der SpriteLibrary) — so ist die
// ganze Geometrie headless pruefbar. origin/fp sind View-Koordinaten wie bei drawFootprint.
struct FootprintHit {
    bool hit = false;
    int strip = 0;      // gezeichneter Streifen
    u32 sx = 0, sy = 0; // Pixel in der Region (Quellkoordinaten, mirror beruecksichtigt)
    f32 depth = 0.f;    // Sortiertiefe dieses Streifens — damit entscheidet sich, wer oben liegt
};
inline FootprintHit footprintHitTest(const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 origin, IVec2 fp, bool mirror,
                                     Vec2 p) {
    FootprintHit h;
    if (r.w == 0 || r.h == 0) return h;
    const Rect rc = footprintScreenRect(r, cam, org, origin, fp);
    // Nicht rc.contains(p): rc.x/rc.y sind ungerundet und weichen am linken/oberen Rand um bis zu ein Pixel von
    // den tatsaechlich gezeichneten Pixeln ab. Dieselbe Rundung wie drawFootprint ist per Konstruktion exakt.
    const i32 dx = static_cast<i32>(std::floor(p.x)) - static_cast<i32>(std::round(rc.x));
    const i32 dy = static_cast<i32>(std::floor(p.y)) - static_cast<i32>(std::round(rc.y));
    if (dx < 0 || dy < 0 || static_cast<u32>(dx) >= r.w || static_cast<u32>(dy) >= r.h) return h;
    const StripHit s = footprintStripAt(r.w, footprintStrips(fp), static_cast<u32>(dx), mirror);
    h.hit = true;
    h.strip = s.strip;
    h.sx = s.px;
    h.sy = static_cast<u32>(dy); // y ist 1:1, der Sprite wird nie vertikal skaliert
    h.depth = footprintStripDepth(origin, fp, s.strip);
    return h;
}

// Zeichnet einen 1x1-Tile-Sprite (64 breit, Anker Rauten-Unterkante) auf Tile t.
inline void drawTileSprite(SpriteBatch& batch, const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 t, u32 color, f32 depth) {
    if (!r.valid()) return;
    const f32 s = cam.scale();
    const Vec2 top = cam.worldToScreen(tileToWorld(static_cast<f32>(t.x), static_cast<f32>(t.y)), org);
    batch.draw(r, top.x - static_cast<f32>(kTileW / 2) * s, top.y + static_cast<f32>(kTileH) * s - static_cast<f32>(r.h), color, depth);
}

// --- Mittenverankerte Anbauten (Animations-Overlays, Devlog 045) ------------------------------------
// Anders als Tile- und Footprint-Sprites haengt ein Overlay nicht an der Rauten-Unterkante, sondern mit
// seiner *Mitte* ueber einem Punkt: `viewPos` in View-Tiles, `z` Welt-Pixel darueber. Das ist die
// Laufzeitfassung von billboard() aus tools/gen-sprites/gen_rot.py und gilt genauso ueber Einheiten
// (Anker = Fusspunkt), weshalb der Helfer nur eine Position und keine Gebaeude kennt.
inline Rect anchoredScreenRect(const SpriteRegion& r, const Camera& cam, Vec2 org, Vec2 viewPos, f32 z) {
    const Vec2 p = cam.worldToScreen(tileToWorld(viewPos.x, viewPos.y), org);
    // Wie drawFootprint/footprintHitTest: einmal runden, damit Bild und Treffertest dieselben Pixel meinen.
    return {std::round(p.x - static_cast<f32>(r.w) * 0.5f), std::round(p.y - z * cam.scale() - static_cast<f32>(r.h) * 0.5f),
            static_cast<f32>(r.w), static_cast<f32>(r.h)};
}

inline void drawAnchored(SpriteBatch& batch, const SpriteRegion& r, const Camera& cam, Vec2 org, Vec2 viewPos, f32 z,
                         u32 color, f32 depth, u32 flags = 0) {
    if (!r.valid()) return;
    const Rect rc = anchoredScreenRect(r, cam, org, viewPos, z);
    batch.drawRect(r, rc.x, rc.y, rc.w, rc.h, color, depth, flags);
}

// Treffertest gegen ein Overlay: welches Pixel der Region liegt unter p? Die Alpha-Abfrage bleibt draussen
// (der Atlas gehoert der SpriteLibrary) — dieselbe Arbeitsteilung wie bei footprintHitTest.
struct AnchoredHit {
    bool hit = false;
    u32 sx = 0, sy = 0;
};
inline AnchoredHit anchoredHitTest(const SpriteRegion& r, const Camera& cam, Vec2 org, Vec2 viewPos, f32 z, Vec2 p) {
    AnchoredHit h;
    if (r.w == 0 || r.h == 0) return h;
    const Rect rc = anchoredScreenRect(r, cam, org, viewPos, z);
    const i32 dx = static_cast<i32>(std::floor(p.x)) - static_cast<i32>(rc.x);
    const i32 dy = static_cast<i32>(std::floor(p.y)) - static_cast<i32>(rc.y);
    if (dx < 0 || dy < 0 || static_cast<u32>(dx) >= r.w || static_cast<u32>(dy) >= r.h) return h;
    h.hit = true;
    h.sx = static_cast<u32>(dx);
    h.sy = static_cast<u32>(dy);
    return h;
}

constexpr f32 kGhostDepth = 1e6f - 1.f; // unter dem Tile-Cursor (1e6), ueber allem anderen

} // namespace anno::gfx
