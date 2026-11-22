#pragma once
#include "gfx/camera3d.h"
#include "gfx/math3d.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

// Ausschnitt der Schattenkarte (Devlog 056): die Sonne schaut parallel auf genau das Stueck Welt, das die Kamera
// gerade zeigt. SDL-frei und in sim_tests geprueft; gezeichnet und gelesen wird die Karte in gfx::MeshRenderer.
namespace neuland::gfx {

// Ecken des Koerpers, in dem Schatten zu sehen sein koennen: die Sichtpyramide der Kamera bis zur Sichttiefe `range`,
// beschnitten auf die Schicht yFloor..yTop, in der alles steht. Geschnitten wird exakt (Ecken der Pyramide in der
// Schicht plus Kanten mal Schichtebenen), nicht geschaetzt: bei flacher Kamera ist das Stueck Boden ein langes
// Trapez, bei steiler ein kleines — die Karte wird danach bemessen und ist entsprechend scharf.
inline void shadowReceivers(const Camera3D& cam, f32 vw, f32 vh, f32 range, f32 yFloor, f32 yTop, std::vector<Vec3>& out) {
    out.clear();
    const Vec3 eye = cam.eye();
    Vec3 v[5] = {eye};
    const Vec2 corners[4] = {{0, 0}, {vw, 0}, {vw, vh}, {0, vh}};
    // Der Strahl aus Camera3D::ray hat den Vorwaerts-Anteil 1: der Parameter ist die Sichttiefe.
    for (int i = 0; i < 4; ++i) v[i + 1] = eye + cam.ray(corners[i], vw, vh).dir * range;
    for (const Vec3& p : v)
        if (p.y >= yFloor && p.y <= yTop) out.push_back(p);
    constexpr int kEdges[8][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {2, 3}, {3, 4}, {4, 1}};
    for (const auto& e : kEdges) {
        const Vec3 a = v[e[0]], b = v[e[1]];
        for (const f32 y : {yFloor, yTop}) {
            if ((a.y - y) * (b.y - y) >= 0.f) continue; // beide Enden auf derselben Seite der Ebene
            out.push_back(a + (b - a) * ((y - a.y) / (b.y - a.y)));
        }
    }
}

struct ShadowFit {
    Mat4 viewProj;         // Welt -> Clip-Raum der Sonne (Tiefe 0 = der Sonne am naechsten)
    f32 texelWorld = 0.f;  // Kantenlaenge eines Texels der Karte in Tiles (die groebere der beiden Richtungen)
    f32 depthWorld = 1.f;  // Tiefe des Ausschnitts in Tiles (Tiefe 1 der Karte)
    bool valid = false;
};

// Parallelprojektion entlang der Sonne, die alle `receivers` enthaelt und nach vorn so weit reicht, dass auch ein
// `casterReach` Tiles hoeher stehender Schattenwerfer ueber jedem von ihnen noch in der Karte liegt.
// Der Ausschnitt rastet in Texelschritten ein und seine Groesse in Stufen von `sizeStep` Tiles: schiebt man die
// Kamera nur, bleibt das Texelraster an der Welt haften und die Schattenkanten flimmern nicht.
inline ShadowFit fitShadow(Vec3 sunDir, std::span<const Vec3> receivers, f32 casterReach, u32 mapSize, f32 sizeStep = 1.f) {
    ShadowFit fit;
    const Vec3 toSun = normalize(sunDir);
    if (receivers.empty() || mapSize == 0 || !(toSun.y > 1e-3f)) return fit;
    const Vec3 f = toSun * -1.f; // Blickrichtung der Sonne
    const Vec3 s = normalize(cross(f, Vec3{0, 1, 0}));
    const Vec3 u = cross(s, f);
    f32 s0 = 1e30f, s1 = -1e30f, u0 = 1e30f, u1 = -1e30f, f0 = 1e30f, f1 = -1e30f;
    for (const Vec3& p : receivers) {
        s0 = std::min(s0, dot(p, s)); s1 = std::max(s1, dot(p, s));
        u0 = std::min(u0, dot(p, u)); u1 = std::max(u1, dot(p, u));
        f0 = std::min(f0, dot(p, f)); f1 = std::max(f1, dot(p, f));
    }
    // Groesse: aufgerundet auf die Stufe, dazu ein Rand fuer den weichen Schattenrand und das Einrasten.
    const f32 n = static_cast<f32>(mapSize);
    auto extent = [&](f32 lo, f32 hi) { return (std::ceil((hi - lo) / sizeStep + 0.05f) + 1.f) * sizeStep; };
    const f32 w = extent(s0, s1), h = extent(u0, u1);
    const f32 tw = w / n, th = h / n;
    // Lage: um die Empfaenger zentriert, dann auf das Texelraster der Welt gerundet.
    const f32 left = std::floor(((s0 + s1) * 0.5f - w * 0.5f) / tw) * tw;
    const f32 bottom = std::floor(((u0 + u1) * 0.5f - h * 0.5f) / th) * th;
    // Tiefe: ein Schattenwerfer liegt um hoechstens casterReach / toSun.y naeher an der Sonne als sein Schatten.
    const f32 zNear = f0 - casterReach / toSun.y - 1.f, zFar = f1 + 1.f;
    fit.viewProj = mul(orthographic(left, left + w, bottom, bottom + h, zNear, zFar), viewFromBasis(s, u, f, Vec3{}));
    fit.texelWorld = std::max(tw, th);
    fit.depthWorld = zFar - zNear;
    fit.valid = true;
    return fit;
}

} // namespace neuland::gfx
