#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"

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

// Zeichnet einen Mehr-Tile-Sprite (Konvention siehe iso.h) in (w+h) Streifen mit eigener Tiefe.
// depthOverride >= 0 zeichnet alle Streifen mit dieser Tiefe (Ghost).
// mirror spiegelt horizontal (Kartendrehung 90/270 Grad ohne gezeichnete Variante): Streifen in umgekehrter
// Reihenfolge, u0/u1 getauscht — der Shader lerpt uv.xy -> uv.zw, der Tausch kostet nichts. origin/fp sind
// View-Koordinaten (bei ungerader Drehung ist fp transponiert), die Tiefe gilt fuer den *Ziel*-Streifen.
inline void drawFootprint(SpriteBatch& batch, const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 origin, IVec2 fp,
                          u32 color = kWhite, f32 depthOverride = -1.f, bool mirror = false) {
    if (!r.valid()) return;
    const Rect rc = footprintScreenRect(r, cam, org, origin, fp);
    const int n = footprintStrips(fp);
    for (int k = 0; k < n; ++k) {
        const StripSpan sp = footprintStripSpan(r.w, n, k, mirror);
        SpriteRegion s = sliceX(r, sp.px0, sp.px1);
        if (mirror) std::swap(s.u0, s.u1);
        const f32 depth = depthOverride >= 0 ? depthOverride : footprintStripDepth(origin, fp, k);
        batch.drawRect(s, rc.x + static_cast<f32>(footprintStripDst(r.w, sp, mirror)), rc.y, static_cast<f32>(sp.px1 - sp.px0), rc.h,
                       color, depth);
    }
}

// Zeichnet einen 1x1-Tile-Sprite (64 breit, Anker Rauten-Unterkante) auf Tile t.
inline void drawTileSprite(SpriteBatch& batch, const SpriteRegion& r, const Camera& cam, Vec2 org, IVec2 t, u32 color, f32 depth) {
    if (!r.valid()) return;
    const f32 s = cam.scale();
    const Vec2 top = cam.worldToScreen(tileToWorld(static_cast<f32>(t.x), static_cast<f32>(t.y)), org);
    batch.draw(r, top.x - static_cast<f32>(kTileW / 2) * s, top.y + static_cast<f32>(kTileH) * s - static_cast<f32>(r.h), color, depth);
}

constexpr f32 kGhostDepth = 1e6f - 1.f; // unter dem Tile-Cursor (1e6), ueber allem anderen

} // namespace anno::gfx
