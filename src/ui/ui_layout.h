#pragma once
#include "core/math.h"
#include "core/types.h"

#include <algorithm>
#include <cmath>

// Layout-Mathe des HUD (M8), header-only und SDL-frei: in sim_tests pruefbar. Masse in "logischen px" (lp) werden
// per uiScale (= displayScale oder --uiscale) in Framebuffer-px umgerechnet, immer gerundet, damit Raender/Zeilen
// bei 1.25/1.5 ganzzahlig bleiben.
namespace neuland::ui {

// Masse in logischen px (uiScale 1)
struct HudMetrics {
    f32 sidebarW = 300, topBarH = 36, tabH = 30, pad = 8, rowH = 22, buttonH = 28, iconSz = 24;
    f32 gridCell = 64, gridGap = 4, scrollBarW = 4, tooltipMaxW = 320;
    f32 checkBox = 16; // Kaestchen der Checkbox (M22)
    f32 minimapH = 180; // Minimap-Rahmen unten in der Seitenleiste (M9), 0 = keine Minimap
    f32 compassH = 32;  // Kompass-Leiste ueber der Minimap (Kartendrehung, Devlog 034): Drehknoepfe + Rose; 0 = keine
    u32 fontSmall = 12, fontBody = 14, fontTitle = 18;
};

struct HudLayout {
    Rect topBar, sidebar, tabBar, content, viewport; // Framebuffer-px
    Rect minimap;                                    // Rahmen unten in der Seitenleiste (w = Content-Breite), h = 0 ohne Minimap
    Rect compass;                                    // Leiste direkt ueber der Minimap (nur mit Minimap), h = 0 ohne
    f32 uiScale = 1.f;
};

inline f32 lp(f32 logical, f32 uiScale) { return std::round(logical * uiScale); }

// Sidebar on the right over the full height, top bar left of it, viewport = the rest (free view of the world).
// The minimap sits at the bottom of the sidebar; the tab content lies between the tab bar and the minimap.
inline HudLayout computeLayout(u32 fbW, u32 fbH, f32 uiScale, const HudMetrics& m = {}) {
    HudLayout l;
    l.uiScale = uiScale;
    const f32 W = static_cast<f32>(fbW), H = static_cast<f32>(fbH);
    const f32 sw = std::min(W, lp(m.sidebarW, uiScale)), th = lp(m.topBarH, uiScale), pad = lp(m.pad, uiScale), tabH = lp(m.tabH, uiScale);
    l.sidebar = {W - sw, 0.f, sw, H};
    l.topBar = {0.f, 0.f, W - sw, th};
    l.tabBar = {l.sidebar.x + pad, pad, sw - 2 * pad, tabH};
    const f32 cy = pad + tabH + pad;
    // The minimap takes at most a quarter of the window height: in a low window the tabs above it need the room (Devlog 098)
    const f32 mmWant = std::min(lp(m.minimapH, uiScale), std::floor(H / 4.f));
    const f32 mmH = m.minimapH > 0.f ? std::min(mmWant, std::max(0.f, H - cy - 2 * pad)) : 0.f;
    l.minimap = {l.sidebar.x + pad, H - pad - mmH, sw - 2 * pad, mmH};
    // Kompass-Leiste ueber der Minimap; ohne Minimap gibt es auch keine Leiste (Rose ohne Karte waere verloren)
    const f32 cpH = mmH > 0.f && m.compassH > 0.f ? std::min(lp(m.compassH, uiScale), std::max(0.f, l.minimap.y - pad - cy - pad)) : 0.f;
    l.compass = {l.sidebar.x + pad, l.minimap.y - pad - cpH, sw - 2 * pad, cpH};
    const f32 contentBottom = cpH > 0.f ? l.compass.y - pad : (mmH > 0.f ? l.minimap.y - pad : H - pad);
    l.content = {l.sidebar.x + pad, cy, sw - 2 * pad, std::max(0.f, contentBottom - cy)};
    l.viewport = {0.f, th, W - sw, std::max(0.f, H - th)};
    return l;
}

// New game: the role an island gets with the next click. 0..presets-1 = AI preset, presets = native village, presets+1 = free.
// What does not fit into the match any more is left out (sim::maxOpponents, Devlog 106).
inline usize nextRole(usize role, usize presets, bool aiFits, bool villageFits) {
    usize next = role > presets ? 0 : role + 1;
    if (next < presets && !aiFits) next = presets;
    if (next == presets && !villageFits) next = presets + 1;
    return next;
}

// Minimap: quadratische Karte (Tile x -> rechts, y -> unten) zentriert im Rahmen, `inset` px Rand.
inline Rect minimapMapRect(Rect frame, f32 inset) {
    const f32 side = std::max(0.f, std::min(frame.w, frame.h) - 2 * inset);
    return {std::round(frame.x + (frame.w - side) * 0.5f), std::round(frame.y + (frame.h - side) * 0.5f), side, side};
}
inline Vec2 tileToMinimap(Rect map, IVec2 worldSize, Vec2 tile) {
    const f32 sx = worldSize.x > 0 ? map.w / static_cast<f32>(worldSize.x) : 0.f, sy = worldSize.y > 0 ? map.h / static_cast<f32>(worldSize.y) : 0.f;
    return {map.x + tile.x * sx, map.y + tile.y * sy};
}
inline Vec2 minimapToTile(Rect map, IVec2 worldSize, Vec2 px) {
    if (map.w <= 0.f || map.h <= 0.f) return {};
    return {(px.x - map.x) / map.w * static_cast<f32>(worldSize.x), (px.y - map.y) / map.h * static_cast<f32>(worldSize.y)};
}

// 9-Slice: Quelle in Sprite-px (Atlas-Region, bereits im Zielmassstab gerastert), Ziel in Framebuffer-px.
// Border wird auf die halbe Zielgroesse geklemmt (kleine Ziele bleiben stimmig). Reihenfolge: 3 Zeilen x 3 Spalten.
struct NineSlice {
    Rect dst[9];
    IRect src[9];
};
inline NineSlice nineSliceRects(Rect dst, u32 spriteW, u32 spriteH, u32 border) {
    NineSlice n;
    const u32 bw = std::min(border, spriteW / 2), bh = std::min(border, spriteH / 2);
    const f32 dbx = std::min(static_cast<f32>(bw), std::floor(dst.w / 2)), dby = std::min(static_cast<f32>(bh), std::floor(dst.h / 2));
    const i32 sx[4] = {0, static_cast<i32>(bw), static_cast<i32>(spriteW - bw), static_cast<i32>(spriteW)};
    const i32 sy[4] = {0, static_cast<i32>(bh), static_cast<i32>(spriteH - bh), static_cast<i32>(spriteH)};
    const f32 dx[4] = {dst.x, dst.x + dbx, dst.right() - dbx, dst.right()};
    const f32 dy[4] = {dst.y, dst.y + dby, dst.bottom() - dby, dst.bottom()};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            const int k = r * 3 + c;
            n.src[k] = {sx[c], sy[r], sx[c + 1] - sx[c], sy[r + 1] - sy[r]};
            n.dst[k] = {dx[c], dy[r], dx[c + 1] - dx[c], dy[r + 1] - dy[r]};
        }
    return n;
}

// Zwei Spalten nebeneinander (Einstellungen: links die Gruppen, rechts deren Werte).
// Die linke Breite wird so geklemmt, dass Luecke und rechte Spalte nie negativ werden.
struct Panes {
    Rect left, right;
};
inline Panes splitPanes(Rect area, f32 leftW, f32 gap) {
    const f32 g = std::clamp(gap, 0.f, std::max(0.f, area.w));
    const f32 lw = std::round(std::clamp(leftW, 0.f, std::max(0.f, area.w - g)));
    return {{area.x, area.y, lw, area.h}, {area.x + lw + g, area.y, std::max(0.f, area.w - lw - g), area.h}};
}

// Zelle `index` in einem Raster mit `cols` Spalten (zeilenweise), Zellgroesse und Abstand in px.
inline Rect gridCellRect(Rect area, int index, int cols, f32 cellW, f32 cellH, f32 gap) {
    const int c = index % std::max(1, cols), r = index / std::max(1, cols);
    return {area.x + static_cast<f32>(c) * (cellW + gap), area.y + static_cast<f32>(r) * (cellH + gap), cellW, cellH};
}
inline int gridRows(int count, int cols) { return cols <= 0 ? 0 : (count + cols - 1) / cols; }

// Slider: Mausposition -> Wert (auf `step` gerundet, geklemmt) und Wert -> Knopf-Mitte.
inline int sliderValue(f32 mouseX, Rect track, int min, int max, int step) {
    if (track.w <= 0.f || max <= min) return min;
    const f32 t = std::clamp((mouseX - track.x) / track.w, 0.f, 1.f);
    const int raw = min + static_cast<int>(std::lround(t * static_cast<f32>(max - min)));
    const int s = std::max(1, step);
    const int snapped = (raw + s / 2) / s * s;
    return std::clamp(snapped, min, max);
}
inline f32 sliderKnobX(int value, Rect track, int min, int max) {
    if (max <= min) return track.x;
    const f32 t = static_cast<f32>(std::clamp(value, min, max) - min) / static_cast<f32>(max - min);
    return track.x + t * track.w;
}

// Scrollbalken (M22): Daumen-Rechteck am rechten Rand von `area` und der Weg zurueck von der
// Maus zum Offset. Vorher rechnete `Hud::endScroll` das inline und der Balken war nur Deko.
// `contentH <= area.h` => leeres Rechteck (kein Balken).
inline Rect scrollThumb(Rect area, f32 contentH, f32 off, f32 barW, f32 minThumb) {
    if (contentH <= area.h || area.h <= 0.f) return {};
    const f32 thumbH = std::max(minThumb, std::round(area.h * area.h / contentH));
    const f32 maxOff = std::max(1.f, contentH - area.h);
    const f32 t = std::clamp(off, 0.f, maxOff) / maxOff;
    return {area.right() - barW, area.y + std::round(t * (area.h - thumbH)), barW, thumbH};
}
// `grabDy` = Abstand Mausdruck zur Daumen-Oberkante, damit der Daumen unter dem Zeiger bleibt.
inline f32 scrollOffsetFromThumb(f32 mouseY, f32 grabDy, Rect area, f32 contentH, f32 thumbH) {
    const f32 maxOff = std::max(0.f, contentH - area.h);
    const f32 span = area.h - thumbH;
    if (span <= 0.f || maxOff <= 0.f) return 0.f;
    const f32 t = std::clamp((mouseY - grabDy - area.y) / span, 0.f, 1.f);
    return std::round(t * maxOff);
}

// Checkbox (M22): quadratisches Kaestchen links in der Zeile, vertikal zentriert.
inline Rect checkBoxRect(Rect row, f32 box) {
    const f32 b = std::min(box, std::min(row.w, row.h));
    return {row.x, row.y + std::round((row.h - b) * 0.5f), b, b};
}

// Rechteck in den Bildschirm schieben (Tooltip), Groesse bleibt (falls es passt).
inline Rect clampToScreen(Rect r, f32 fbW, f32 fbH) {
    r.x = std::max(0.f, std::min(r.x, fbW - r.w));
    r.y = std::max(0.f, std::min(r.y, fbH - r.h));
    return r;
}

} // namespace neuland::ui
