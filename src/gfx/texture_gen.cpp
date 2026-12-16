#include "gfx/texture_gen.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace neuland::gfx {

namespace {

using data::MaterialDef;
using data::MaterialPattern;

constexpr f32 kTwoPi = 6.28318530717958647692f;
constexpr f32 kSunU = -0.90f, kSunV = 0.43f; // towards the sun on the ground (u = x, v = z), for MaterialDef::relief

f32 hash01(i32 x, i32 y, u32 seed) {
    u32 h = static_cast<u32>(x) * 0x9E3779B1u ^ static_cast<u32>(y) * 0x85EBCA77u ^ seed * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<f32>(h >> 8) * (1.f / 16777216.f);
}
i32 wrap(i32 a, i32 n) {
    const i32 m = a % n;
    return m < 0 ? m + n : m;
}
f32 fract(f32 x) { return x - std::floor(x); }
f32 smooth(f32 a, f32 b, f32 x) {
    const f32 t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// Wertrauschen auf einem Gitter, das sich nach (px, py) Zellen wiederholt.
f32 valueNoise(f32 x, f32 y, i32 px, i32 py, u32 seed) {
    const f32 fx = std::floor(x), fy = std::floor(y);
    const i32 ix = static_cast<i32>(fx), iy = static_cast<i32>(fy);
    f32 tx = x - fx, ty = y - fy;
    tx = tx * tx * tx * (tx * (tx * 6.f - 15.f) + 10.f);
    ty = ty * ty * ty * (ty * (ty * 6.f - 15.f) + 10.f);
    const i32 x0 = wrap(ix, px), x1 = wrap(ix + 1, px), y0 = wrap(iy, py), y1 = wrap(iy + 1, py);
    const f32 a = hash01(x0, y0, seed), b = hash01(x1, y0, seed), c = hash01(x0, y1, seed), d = hash01(x1, y1, seed);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}
// Mehrere Oktaven, jede doppelt so fein und halb so stark; (u, v) in [0, 1), Ergebnis etwa 0..1.
f32 fbm(f32 u, f32 v, i32 cu, i32 cv, i32 octaves, u32 seed) {
    f32 sum = 0.f, amp = 1.f, norm = 0.f;
    for (i32 k = 0; k < octaves; ++k) {
        sum += amp * valueNoise(u * static_cast<f32>(cu), v * static_cast<f32>(cv), cu, cv, seed + static_cast<u32>(k) * 101u);
        norm += amp;
        amp *= 0.5f;
        cu *= 2;
        cv *= 2;
    }
    return sum / norm;
}

// Ein Texel des Musters, noch ohne Normierung. (u, v) in [0, 1).
f32 texel(const MaterialDef& m, f32 u, f32 v) {
    const i32 cu = std::max(1, m.count[0]), cv = std::max(1, m.count[1]);
    // Zellgroesse in Tiles: Fugen sollen in beiden Richtungen gleich breit sein, auch wenn die Zelle laenglich ist.
    const f32 cellW = m.size[0] / static_cast<f32>(cu), cellH = m.size[1] / static_cast<f32>(cv);
    const f32 gapW = m.gap * std::min(cellW, cellH);
    const f32 fine = fbm(u, v, cu * 4, cv * 4, 3, m.seed + 7u) - 0.5f; // feines Korn ueber allem
    switch (m.pattern) {
    case MaterialPattern::Noise: return fbm(u, v, cu, cv, m.octaves, m.seed);
    case MaterialPattern::Bricks: {
        const i32 rows = cv + (cv > 1 ? (cv & 1) : 0); // Laeuferverband: gerade Reihenzahl, sonst passt die Naht nicht
        const f32 y = v * static_cast<f32>(rows);
        const i32 row = static_cast<i32>(std::floor(y));
        const f32 x = u * static_cast<f32>(cu) + ((row & 1) ? 0.5f : 0.f);
        const i32 col = wrap(static_cast<i32>(std::floor(x)), cu);
        const f32 fx = fract(x), fy = fract(y);
        const f32 d = std::min(std::min(fx, 1.f - fx) * cellW, std::min(fy, 1.f - fy) * (m.size[1] / static_cast<f32>(rows)));
        const f32 stone = 0.62f + m.vary * (hash01(col, row, m.seed) - 0.5f) + m.grain * fine;
        return 0.22f + (stone - 0.22f) * smooth(gapW * 0.3f, gapW * 0.7f, d);
    }
    case MaterialPattern::Shingles: {
        const i32 rows = cv + (cv > 1 ? (cv & 1) : 0);
        const f32 y = v * static_cast<f32>(rows);
        const i32 row = static_cast<i32>(std::floor(y));
        const f32 x = u * static_cast<f32>(cu) + ((row & 1) ? 0.5f : 0.f);
        const i32 col = wrap(static_cast<i32>(std::floor(x)), cu);
        const f32 fx = fract(x), fy = fract(y);
        // Unten (fy = 0) liegt die helle Stirnkante der Schindel, oben verschwindet sie im Schatten der Reihe darueber.
        f32 t = 0.60f + m.vary * (hash01(col, row, m.seed) - 0.5f) + m.grain * fine;
        t += 0.14f * (1.f - smooth(0.f, 0.22f, fy));
        t *= 1.f - 0.62f * smooth(0.62f, 1.f, fy);
        const f32 side = std::min(fx, 1.f - fx) * cellW;
        return t * (0.55f + 0.45f * smooth(gapW * 0.2f, gapW * 0.6f, side));
    }
    case MaterialPattern::Planks: {
        const f32 y = v * static_cast<f32>(cv);
        const i32 row = static_cast<i32>(std::floor(y));
        const f32 fy = fract(y);
        // Maserung: entlang des Bretts langgezogen, je Brett anders verschoben.
        const f32 shift = hash01(row, 11, m.seed);
        const f32 grainV = fbm(fract(u + shift), v, cu, cv * 6, 3, m.seed + 3u) - 0.5f;
        f32 t = 0.60f + m.vary * (hash01(row, 5, m.seed) - 0.5f) + m.grain * grainV * 1.6f;
        t = 0.20f + (t - 0.20f) * smooth(gapW * 0.3f, gapW * 0.7f, std::min(fy, 1.f - fy) * cellH);
        // Ein Stoss je Brett, irgendwo entlang seiner Laenge.
        const f32 joint = std::abs(fract(u - hash01(row, 23, m.seed)) - 0.5f) * m.size[0];
        return t * (0.6f + 0.4f * smooth(gapW * 0.2f, gapW * 0.5f, joint));
    }
    case MaterialPattern::Cobble: {
        // Ein verschobener Punkt je Gitterzelle; der Abstand zur Grenze zwischen naechstem und zweitnaechstem Stein
        // gibt die Fuge.
        const f32 x = u * static_cast<f32>(cu), y = v * static_cast<f32>(cv);
        const i32 ix = static_cast<i32>(std::floor(x)), iy = static_cast<i32>(std::floor(y));
        f32 d1 = 1e9f, d2 = 1e9f;
        i32 bx = 0, by = 0;
        f32 toX = 0.f, toY = 0.f; // from the middle of the stone to the texel
        for (i32 oy = -1; oy <= 1; ++oy)
            for (i32 ox = -1; ox <= 1; ++ox) {
                const i32 gx = ix + ox, gy = iy + oy;
                const i32 wx = wrap(gx, cu), wy = wrap(gy, cv);
                const f32 px = static_cast<f32>(gx) + 0.2f + 0.6f * hash01(wx, wy, m.seed);
                const f32 py = static_cast<f32>(gy) + 0.2f + 0.6f * hash01(wx, wy, m.seed + 1u);
                const f32 dx = (px - x) * cellW, dy = (py - y) * cellH;
                const f32 d = std::sqrt(dx * dx + dy * dy);
                if (d < d1) {
                    d2 = d1;
                    d1 = d;
                    bx = wx;
                    by = wy;
                    toX = -dx;
                    toY = -dy;
                } else if (d < d2) {
                    d2 = d;
                }
            }
        const f32 stone = 0.60f + m.vary * (hash01(bx, by, m.seed + 2u) - 0.5f) + m.grain * fine;
        const f32 edge = (d2 - d1) * 0.5f, half = 0.5f * std::min(cellW, cellH);
        const f32 domed = stone + m.relief * (0.5f * kSunU * toX + 0.5f * kSunV * toY) / half - m.relief * 0.35f * (1.f - smooth(0.f, half * 0.7f, edge));
        return 0.22f + (domed - 0.22f) * smooth(gapW * 0.25f, gapW * 0.9f, edge);
    }
    case MaterialPattern::Sand: {
        // Ripples: rising slowly, falling off sharply, bent by noise and fading out where the sand lies calm.
        const f32 bend = 1.6f * (valueNoise(u * static_cast<f32>(cu), v * static_cast<f32>(cu), cu, cu, m.seed) - 0.5f) + 0.5f * (valueNoise(u * static_cast<f32>(3 * cu), v * static_cast<f32>(3 * cu), 3 * cu, 3 * cu, m.seed + 1u) - 0.5f);
        const f32 f = fract(v * static_cast<f32>(cv) + bend);
        const f32 crest = f < 0.78f ? f / 0.78f : 1.f - (f - 0.78f) / 0.22f * 1.35f;
        const f32 calm = smooth(m.gap, m.gap + 0.25f, fbm(u, v, 3, 3, 2, m.seed + 2u));
        // Grains: single dark and light ones, each a couple of texels wide
        const i32 gn = 120;
        const f32 grain = hash01(static_cast<i32>(u * static_cast<f32>(gn)), static_cast<i32>(v * static_cast<f32>(gn)), m.seed + 3u);
        return 0.5f + m.vary * calm * (crest - 0.5f) + m.grain * ((grain > 0.93f ? 1.f : grain < 0.07f ? -1.f : 0.f) + 0.5f * (grain - 0.5f));
    }
    case MaterialPattern::Rock: {
        // Two sizes of broken faces. Each face is a plane tilted its own way, so it has a light and a dark side.
        f32 t = 0.5f + m.grain * fine;
        for (u32 level = 0; level < 2; ++level) {
            const i32 nu = cu * (level ? 3 : 1), nv = cv * (level ? 3 : 1);
            const u32 sd = m.seed + 57u * level;
            const f32 x = u * static_cast<f32>(nu), y = v * static_cast<f32>(nv);
            const i32 ix = static_cast<i32>(std::floor(x)), iy = static_cast<i32>(std::floor(y));
            f32 d1 = 1e9f, d2 = 1e9f, toX = 0.f, toY = 0.f;
            i32 bx = 0, by = 0;
            for (i32 oy = -1; oy <= 1; ++oy)
                for (i32 ox = -1; ox <= 1; ++ox) {
                    const i32 gx = ix + ox, gy = iy + oy, wx = wrap(gx, nu), wy = wrap(gy, nv);
                    const f32 dx = x - (static_cast<f32>(gx) + 0.1f + 0.8f * hash01(wx, wy, sd)), dy = y - (static_cast<f32>(gy) + 0.1f + 0.8f * hash01(wx, wy, sd + 1u));
                    const f32 d = std::abs(dx) + std::abs(dy) + 0.35f * std::max(std::abs(dx), std::abs(dy)); // not round: angular borders
                    if (d < d1) {
                        d2 = d1;
                        d1 = d;
                        bx = wx;
                        by = wy;
                        toX = dx;
                        toY = dy;
                    } else if (d < d2) {
                        d2 = d;
                    }
                }
            const f32 tilt = kTwoPi * hash01(bx, by, sd + 2u), weight = level ? 0.45f : 1.f;
            t += weight * m.vary * ((hash01(bx, by, sd + 3u) - 0.5f) + 0.5f * (std::cos(tilt) * toX + std::sin(tilt) * toY));
            t -= weight * 0.35f * (1.f - smooth(m.gap * 0.4f, m.gap, d2 - d1)) * smooth(0.35f, 0.6f, hash01(bx, by, sd + 4u)); // not every edge is a crack
        }
        return t;
    }
    case MaterialPattern::Meadow: {
        // One blade per cell and layer, the upper layer over the lower one. Each is a narrow triangle: broad at the foot,
        // lighter towards the tip, with a dark line of shadow beside it.
        f32 t = 0.40f + 0.22f * (fbm(u, v, 4, 4, 3, m.seed + 9u) - 0.5f) + m.grain * fine;
        const f32 x = u * static_cast<f32>(cu), y = v * static_cast<f32>(cv);
        const i32 ix = static_cast<i32>(std::floor(x)), iy = static_cast<i32>(std::floor(y));
        for (u32 layer = 0; layer < 2; ++layer)
            for (i32 oy = -1; oy <= 1; ++oy)
                for (i32 ox = -1; ox <= 1; ++ox) {
                    const i32 gx = ix + ox, gy = iy + oy, wx = wrap(gx, cu), wy = wrap(gy, cv);
                    const u32 sd = m.seed + 31u * layer;
                    const f32 ang = kTwoPi * hash01(wx, wy, sd), len = 0.55f + 0.40f * hash01(wx, wy, sd + 1u);
                    const f32 dx = std::cos(ang), dy = std::sin(ang);
                    const f32 px = x - (static_cast<f32>(gx) + 0.2f + 0.6f * hash01(wx, wy, sd + 2u)), py = y - (static_cast<f32>(gy) + 0.2f + 0.6f * hash01(wx, wy, sd + 3u));
                    const f32 along = (px * dx + py * dy) / len, across = px * dy - py * dx;
                    if (along < 0.f || along > 1.f) continue;
                    const f32 half = m.gap * (1.f - along);
                    t -= 0.14f * (1.f - smooth(half, half + 0.07f, std::abs(across + 0.05f)));
                    const f32 blade = 0.52f + m.vary * (hash01(wx, wy, sd + 4u) - 0.35f) + 0.18f * along;
                    t += (blade - t) * (1.f - smooth(half * 0.8f, half + 0.02f, std::abs(across)));
                }
        return t;
    }
    case MaterialPattern::Gravel: {
        // Earth: fine grain with darker, damp patches. On it at most one pebble per cell: an angular shape with a hard edge, a
        // light and a dark side and a little shadow.
        f32 t = 0.50f + 0.16f * (fbm(u, v, 5, 5, 3, m.seed + 9u) - 0.5f) + m.grain * fine;
        const f32 x = u * static_cast<f32>(cu), y = v * static_cast<f32>(cv);
        const i32 ix = static_cast<i32>(std::floor(x)), iy = static_cast<i32>(std::floor(y));
        for (i32 oy = -1; oy <= 1; ++oy)
            for (i32 ox = -1; ox <= 1; ++ox) {
                const i32 gx = ix + ox, gy = iy + oy, wx = wrap(gx, cu), wy = wrap(gy, cv);
                if (hash01(wx, wy, m.seed + 3u) > m.vary) continue;
                const f32 dx = x - (static_cast<f32>(gx) + 0.25f + 0.5f * hash01(wx, wy, m.seed)), dy = y - (static_cast<f32>(gy) + 0.25f + 0.5f * hash01(wx, wy, m.seed + 1u));
                const f32 big = hash01(wx, wy, m.seed + 4u), radius = 0.14f + 0.24f * big * big;
                // Distance in a rounded-off polygon with five or six corners
                const f32 corners = 5.f + std::floor(2.f * hash01(wx, wy, m.seed + 5u)), turn = kTwoPi * hash01(wx, wy, m.seed + 6u);
                auto shape = [&](f32 px, f32 py) {
                    const f32 a = std::atan2(py, px) + turn, part = kTwoPi / corners;
                    return std::sqrt(px * px + py * py) * std::cos(a - part * std::floor(a / part + 0.5f));
                };
                const f32 shadow = shape(dx + kSunU * 0.10f, dy + kSunV * 0.10f);
                t -= 0.22f * m.relief * (1.f - smooth(radius * 0.95f, radius * 1.15f, shadow));
                const f32 inside = 1.f - smooth(radius * 0.86f, radius, shape(dx, dy));
                const f32 stone = 0.58f + 0.26f * hash01(wx, wy, m.seed + 7u) + m.relief * 0.30f * (kSunU * dx + kSunV * dy) / radius;
                t += (stone - t) * inside;
            }
        return t;
    }
    case MaterialPattern::Rows: {
        const f32 fy = fract(v * static_cast<f32>(cv));
        const f32 ridge = 0.5f - 0.5f * std::cos(fy * kTwoPi); // 0 in der Furche, 1 auf dem Kamm
        const f32 clump = fbm(u, v, cu, cv, 2, m.seed);         // Bueschel entlang der Reihe
        return 0.30f + 0.55f * ridge * (1.f - m.vary + m.vary * 2.f * clump) + m.grain * fine;
    }
    }
    return 0.5f;
}

// Halbiert eine Stufe (Mittel aus 2x2); src hat `layers` Schichten der Kantenlaenge `size`.
std::vector<u8> halve(const std::vector<u8>& src, u32 size, u32 layers) {
    const u32 half = size / 2;
    std::vector<u8> dst(static_cast<usize>(half) * half * layers);
    for (u32 l = 0; l < layers; ++l) {
        const u8* s = src.data() + static_cast<usize>(l) * size * size;
        u8* d = dst.data() + static_cast<usize>(l) * half * half;
        for (u32 y = 0; y < half; ++y)
            for (u32 x = 0; x < half; ++x) {
                const u32 a = s[(2 * y) * size + 2 * x], b = s[(2 * y) * size + 2 * x + 1];
                const u32 c = s[(2 * y + 1) * size + 2 * x], e = s[(2 * y + 1) * size + 2 * x + 1];
                d[y * half + x] = static_cast<u8>((a + b + c + e + 2) / 4);
            }
    }
    return dst;
}

} // namespace

void generateMaterial(const MaterialDef& def, u32 size, std::span<u8> out) {
    const usize n = static_cast<usize>(size) * size;
    if (out.size() < n || size == 0) return;
    std::vector<f32> t(n);
    f64 sum = 0.0;
    for (u32 y = 0; y < size; ++y)
        for (u32 x = 0; x < size; ++x) {
            const f32 val = texel(def, (static_cast<f32>(x) + 0.5f) / static_cast<f32>(size), (static_cast<f32>(y) + 0.5f) / static_cast<f32>(size));
            t[static_cast<usize>(y) * size + x] = val;
            sum += val;
        }
    // Mittelwert auf 0.5 und die groesste Abweichung auf den vollen Bereich: so traegt `strength` allein die Staerke.
    const f32 mean = static_cast<f32>(sum / static_cast<f64>(n));
    f32 dev = 0.f;
    for (const f32 v : t) dev = std::max(dev, std::abs(v - mean));
    const f32 scale = dev > 1e-6f ? 0.5f / dev : 0.f;
    for (usize i = 0; i < n; ++i) out[i] = static_cast<u8>(std::clamp((0.5f + (t[i] - mean) * scale) * 255.f + 0.5f, 0.f, 255.f));
}

MaterialAtlas buildMaterialAtlas(std::span<const MaterialDef> defs, u32 size) {
    MaterialAtlas a;
    a.size = size;
    const usize count = std::min<usize>(defs.size(), data::kMaxMaterials);
    a.layers = static_cast<u32>(std::max<usize>(count, std::size(data::kTerrainMaterials)) + 1);
    const usize layerBytes = static_cast<usize>(size) * size;
    a.info.assign(a.layers, {});
    a.mips.emplace_back(layerBytes * a.layers, u8{128}); // neutral, wo kein Material steht
    for (usize i = 0; i < count; ++i) {
        const MaterialDef& d = defs[i];
        if (!(d.strength > 0.f)) continue; // nie in der Datei genannt (feste Gelaende-Schicht) oder bewusst aus
        generateMaterial(d, size, std::span<u8>(a.mips[0]).subspan((i + 1) * layerBytes, layerBytes));
        a.info[i + 1] = {1.f / d.size[0], 1.f / d.size[1], d.strength};
    }
    for (u32 s = size; s > 1; s /= 2) a.mips.push_back(halve(a.mips.back(), s, a.layers));
    return a;
}

} // namespace neuland::gfx
