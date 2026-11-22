#pragma once
#include "core/math.h"
#include "core/types.h"

#include <cmath>

// 3D-Mathe der Szene (Devlog 052). SDL-frei und header-only, damit Kamera und
// Gelaendenetz in sim_tests pruefbar bleiben.
//
// Konventionen — an genau dieser Stelle festgelegt, alle anderen Dateien folgen:
//   * Welt: rechtshaendig, y nach oben. x = Tile-x, z = Tile-y, 1 Einheit = 1 Tile. Tile (tx, ty) belegt
//     [tx, tx+1) x [ty, ty+1) auf der Bodenebene y = 0. Von oben gesehen dreht x -> z im Uhrzeigersinn —
//     dieselbe Haendigkeit wie die 2D-Ansicht (Tile +x nach rechts-unten, +y nach links-unten), die Karte
//     steht also nicht gespiegelt.
//   * Matrizen: spaltenweise abgelegt (m[spalte * 4 + zeile]), Spaltenvektoren, clip = P * V * welt. Das ist
//     zugleich das Default-Layout von HLSL-cbuffern, der Shader rechnet mul(viewProj, float4(pos, 1)).
//   * Clip-Raum wie SDL_GPU auf allen Backends: y nach oben, Tiefe 0..1.
namespace neuland::gfx {

constexpr f32 kPi = 3.14159265358979323846f;
constexpr f32 radians(f32 deg) { return deg * (kPi / 180.f); }

struct Vec3 {
    f32 x = 0, y = 0, z = 0;
    constexpr Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3& operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
};
constexpr f32 dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline f32 length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) { const f32 l = length(v); return l > 0 ? v * (1.f / l) : Vec3{}; }

struct Vec4 {
    f32 x = 0, y = 0, z = 0, w = 0;
};

struct Mat4 {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    constexpr f32& at(int col, int row) { return m[col * 4 + row]; }
    constexpr f32 at(int col, int row) const { return m[col * 4 + row]; }
};

constexpr Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) {
            f32 s = 0;
            for (int k = 0; k < 4; ++k) s += a.at(k, row) * b.at(c, k);
            r.at(c, row) = s;
        }
    return r;
}

constexpr Vec4 transform(const Mat4& m, Vec3 p) {
    return {m.at(0, 0) * p.x + m.at(1, 0) * p.y + m.at(2, 0) * p.z + m.at(3, 0),
            m.at(0, 1) * p.x + m.at(1, 1) * p.y + m.at(2, 1) * p.z + m.at(3, 1),
            m.at(0, 2) * p.x + m.at(1, 2) * p.y + m.at(2, 2) * p.z + m.at(3, 2),
            m.at(0, 3) * p.x + m.at(1, 3) * p.y + m.at(2, 3) * p.z + m.at(3, 3)};
}

// Blickmatrix aus einer orthonormalen Basis (rechts s, oben u, vorwaerts f) und der Augposition.
constexpr Mat4 viewFromBasis(Vec3 s, Vec3 u, Vec3 f, Vec3 eye) {
    Mat4 r;
    r.at(0, 0) = s.x; r.at(1, 0) = s.y; r.at(2, 0) = s.z; r.at(3, 0) = -dot(s, eye);
    r.at(0, 1) = u.x; r.at(1, 1) = u.y; r.at(2, 1) = u.z; r.at(3, 1) = -dot(u, eye);
    r.at(0, 2) = -f.x; r.at(1, 2) = -f.y; r.at(2, 2) = -f.z; r.at(3, 2) = dot(f, eye);
    return r;
}

// Perspektive, rechtshaendig, Tiefe 0 (nah) .. 1 (fern).
inline Mat4 perspective(f32 fovY, f32 aspect, f32 zNear, f32 zFar) {
    const f32 f = 1.f / std::tan(fovY * 0.5f);
    Mat4 r;
    r.at(0, 0) = f / aspect;
    r.at(1, 1) = f;
    r.at(2, 2) = zFar / (zNear - zFar);
    r.at(2, 3) = -1.f;
    r.at(3, 2) = -(zFar * zNear) / (zFar - zNear);
    r.at(3, 3) = 0.f;
    return r;
}

// Parallelprojektion, rechtshaendig, Tiefe 0 (nah) .. 1 (fern). Fuer die Vorschaubilder der Modelle (gfx/icon_atlas.h).
constexpr Mat4 orthographic(f32 left, f32 right, f32 bottom, f32 top, f32 zNear, f32 zFar) {
    Mat4 r;
    r.at(0, 0) = 2.f / (right - left);
    r.at(1, 1) = 2.f / (top - bottom);
    r.at(2, 2) = -1.f / (zFar - zNear);
    r.at(3, 0) = -(right + left) / (right - left);
    r.at(3, 1) = -(top + bottom) / (top - bottom);
    r.at(3, 2) = -zNear / (zFar - zNear);
    return r;
}

// Schnitt Strahl / Dreieck (Moeller-Trumbore), von beiden Seiten. `t` = Parameter entlang `d` (nicht normiert).
// Fuer den Treffertest gegen Modelle und Gelaende (Devlog 055).
inline bool rayTriangle(Vec3 o, Vec3 d, Vec3 a, Vec3 b, Vec3 c, f32& t) {
    const Vec3 e1 = b - a, e2 = c - a;
    const Vec3 p = cross(d, e2);
    const f32 det = dot(e1, p);
    if (std::abs(det) < 1e-12f) return false; // parallel oder entartetes Dreieck
    const f32 inv = 1.f / det;
    const Vec3 s = o - a;
    const f32 u = dot(s, p) * inv;
    if (u < 0.f || u > 1.f) return false;
    const Vec3 q = cross(s, e1);
    const f32 v = dot(d, q) * inv;
    if (v < 0.f || u + v > 1.f) return false;
    t = dot(e2, q) * inv;
    return t > 0.f;
}

// Sichtkoerper als sechs Ebenen (Normale nach innen): ein Punkt p liegt drin, wenn fuer alle Ebenen
// dot(n, p) + d >= 0. Aus der kombinierten Matrix abgelesen (Gribb/Hartmann), fuer Tiefe 0..1.
struct Frustum {
    Vec4 planes[6];

    static Frustum from(const Mat4& vp) {
        auto row = [&](int r) { return Vec4{vp.at(0, r), vp.at(1, r), vp.at(2, r), vp.at(3, r)}; };
        auto add = [](Vec4 a, Vec4 b) { return Vec4{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; };
        auto sub = [](Vec4 a, Vec4 b) { return Vec4{a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; };
        const Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
        return {{add(r3, r0), sub(r3, r0), add(r3, r1), sub(r3, r1), r2, sub(r3, r2)}};
    }
    // Achsparalleler Quader [lo, hi]: false nur, wenn er sicher ganz draussen liegt (konservativ).
    bool intersectsBox(Vec3 lo, Vec3 hi) const {
        for (const Vec4& p : planes) {
            const Vec3 v{p.x >= 0 ? hi.x : lo.x, p.y >= 0 ? hi.y : lo.y, p.z >= 0 ? hi.z : lo.z};
            if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0) return false;
        }
        return true;
    }
};

} // namespace neuland::gfx
