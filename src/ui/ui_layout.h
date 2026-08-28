#pragma once
#include "core/math.h"
#include "core/types.h"

#include <algorithm>
#include <cmath>

// Layout-Mathe des HUD (M8), header-only und SDL-frei: in sim_tests pruefbar. Masse in "logischen px" (lp) werden
// per uiScale (= displayScale oder --uiscale) in Framebuffer-px umgerechnet, immer gerundet, damit Raender/Zeilen
// bei 1.25/1.5 ganzzahlig bleiben.
namespace anno::ui {

// Masse in logischen px (uiScale 1)
struct HudMetrics {
    f32 sidebarW = 300, topBarH = 36, tabH = 30, pad = 8, rowH = 22, buttonH = 28, iconSz = 24;
    f32 gridCell = 64, gridGap = 4, scrollBarW = 4, tooltipMaxW = 320;
    u32 fontSmall = 12, fontBody = 14, fontTitle = 18;
};

struct HudLayout {
    Rect topBar, sidebar, tabBar, content, viewport; // Framebuffer-px
    f32 uiScale = 1.f;
};

inline f32 lp(f32 logical, f32 uiScale) { return std::round(logical * uiScale); }

// Seitenleiste rechts ueber die volle Hoehe, Top-Bar links davon, Viewport = Rest (freier Blick auf die Welt).
inline HudLayout computeLayout(u32 fbW, u32 fbH, f32 uiScale, const HudMetrics& m = {}) {
    HudLayout l;
    l.uiScale = uiScale;
    const f32 W = static_cast<f32>(fbW), H = static_cast<f32>(fbH);
    const f32 sw = std::min(W, lp(m.sidebarW, uiScale)), th = lp(m.topBarH, uiScale), pad = lp(m.pad, uiScale), tabH = lp(m.tabH, uiScale);
    l.sidebar = {W - sw, 0.f, sw, H};
    l.topBar = {0.f, 0.f, W - sw, th};
    l.tabBar = {l.sidebar.x + pad, pad, sw - 2 * pad, tabH};
    const f32 cy = pad + tabH + pad;
    l.content = {l.sidebar.x + pad, cy, sw - 2 * pad, std::max(0.f, H - cy - pad)};
    l.viewport = {0.f, th, W - sw, std::max(0.f, H - th)};
    return l;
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

// Rechteck in den Bildschirm schieben (Tooltip), Groesse bleibt (falls es passt).
inline Rect clampToScreen(Rect r, f32 fbW, f32 fbH) {
    r.x = std::max(0.f, std::min(r.x, fbW - r.w));
    r.y = std::max(0.f, std::min(r.y, fbH - r.h));
    return r;
}

} // namespace anno::ui
