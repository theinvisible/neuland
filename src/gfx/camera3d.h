#pragma once
#include "gfx/math3d.h"

#include <algorithm>
#include <cmath>

// Orbit-Kamera der 3D-Szene (Devlog 052): schaut auf einen Punkt der Bodenebene, frei drehbar
// (yaw), frei neigbar (pitch, begrenzt) und stufenlos im Abstand. Reiner Ansichtszustand wie gfx::Camera — die Sim
// kennt nichts davon. SDL-frei, in sim_tests geprueft.
namespace neuland::gfx {

struct Ray3 {
    Vec3 origin, dir; // dir ist nicht normiert
};

struct Camera3D {
    // Grenzen. Die Neigung bleibt deutlich ueber dem Horizont: bei kPitchMin und kFovY trifft auch der oberste
    // Bildschirmstrahl noch den Boden (kPitchMin - kFovY/2 > 0), es gibt also nie Himmel im Bild, und die
    // Sichtweite bleibt ein kleines Vielfaches des Abstands (Chunk-Culling, Tiefenpuffer).
    static constexpr f32 kFovY = radians(30.f);
    static constexpr f32 kPitchMin = radians(22.f);
    static constexpr f32 kPitchMax = radians(85.f);
    static constexpr f32 kDistMin = 6.f;
    static constexpr f32 kDistMax = 400.f;
    static constexpr f32 kDefaultPitch = radians(38.f);
    static constexpr f32 kDefaultDist = 42.f;

    Vec2 target{};               // Welt-Tile (kontinuierlich) auf der Bodenebene, auf das die Kamera schaut
    f32 yaw = 0.f;               // rad. 0 = Blick aus Suedost wie der fruehere Iso-Renderer, +90 Grad = eine Vierteldrehung weiter
    f32 pitch = kDefaultPitch;   // rad ueber dem Horizont (90 Grad = senkrecht von oben)
    f32 dist = kDefaultDist;     // Abstand Auge -> Ziel in Tiles

    // Richtung Ziel -> Auge in der Bodenebene. yaw 0 legt das Auge nach (+x, +z): Tile +x zeigt dann nach
    // rechts-unten, +y nach links-unten — die Ausrichtung des frueheren Iso-Renderers bei Kartendrehung 0.
    Vec3 forward() const {
        const f32 a = yaw + radians(45.f);
        const f32 ch = std::cos(pitch);
        return {-std::cos(a) * ch, -std::sin(pitch), -std::sin(a) * ch};
    }
    Vec3 right() const { return normalize(cross(forward(), Vec3{0, 1, 0})); }
    Vec3 up() const { return cross(right(), forward()); }
    Vec3 eye() const { return Vec3{target.x, 0.f, target.y} - forward() * dist; }

    // Nah-/Fernebene haengen am Abstand: so bleibt die Tiefenaufloesung ueber den ganzen Zoombereich gleich.
    f32 zNear() const { return std::max(0.25f, dist * 0.08f); }
    f32 zFar() const { return dist * 8.f + 64.f; }

    Mat4 viewProj(f32 aspect) const {
        return mul(perspective(kFovY, aspect, zNear(), zFar()), viewFromBasis(right(), up(), forward(), eye()));
    }

    // Strahl durch einen Framebuffer-Pixel (Ursprung oben links).
    Ray3 ray(Vec2 px, f32 vw, f32 vh) const {
        const f32 t = std::tan(kFovY * 0.5f);
        const f32 nx = (px.x / vw) * 2.f - 1.f, ny = 1.f - (px.y / vh) * 2.f;
        return {eye(), forward() + right() * (nx * t * (vw / vh)) + up() * (ny * t)};
    }
    // Schnitt des Pixelstrahls mit der Ebene y = planeY -> kontinuierliche Welt-Tile-Koordinate. false, wenn der
    // Strahl die Ebene nicht vor der Kamera trifft (kann bei den Neigungsgrenzen oben nicht vorkommen).
    bool groundHit(Vec2 px, f32 vw, f32 vh, Vec2& out, f32 planeY = 0.f) const {
        const Ray3 r = ray(px, vw, vh);
        if (r.dir.y >= -1e-6f) return false;
        const f32 t = (planeY - r.origin.y) / r.dir.y;
        out = {r.origin.x + r.dir.x * t, r.origin.z + r.dir.z * t};
        return true;
    }
    // Weltpunkt -> Framebuffer-Pixel. false, wenn er hinter der Kamera liegt.
    bool project(Vec3 p, f32 vw, f32 vh, Vec2& out) const {
        const Vec4 c = transform(viewProj(vw / vh), p);
        if (c.w <= 1e-6f) return false;
        out = {(c.x / c.w * 0.5f + 0.5f) * vw, (0.5f - c.y / c.w * 0.5f) * vh};
        return true;
    }

    void clamp() {
        pitch = std::clamp(pitch, kPitchMin, kPitchMax);
        dist = std::clamp(dist, kDistMin, kDistMax);
        yaw = std::remainder(yaw, 2.f * kPi); // haelt den Winkel klein (f32-Genauigkeit nach langem Drehen)
    }
    // Ziel so verschieben, dass der Bodenpunkt `tile` unter dem Pixel `px` liegt. Verschieben des Ziels verschiebt
    // das ganze Bild starr ueber den Boden — ein Schritt reicht, es braucht keine Iteration.
    void placeUnder(Vec2 tile, Vec2 px, f32 vw, f32 vh) {
        Vec2 cur;
        if (groundHit(px, vw, vh, cur)) target += tile - cur;
    }
    // Zoomen (Faktor < 1 = naeher), der Bodenpunkt unter `px` bleibt stehen.
    void zoomAt(f32 factor, Vec2 px, f32 vw, f32 vh) {
        Vec2 before;
        const bool hit = groundHit(px, vw, vh, before);
        dist *= factor;
        clamp();
        if (hit) placeUnder(before, px, vw, vh);
    }
    // Drehen/Neigen um den Bodenpunkt unter `px` (die Mitte des freien Viewports): der bleibt stehen.
    void orbit(f32 dYaw, f32 dPitch, Vec2 px, f32 vw, f32 vh) {
        Vec2 before;
        const bool hit = groundHit(px, vw, vh, before);
        yaw += dYaw;
        pitch += dPitch;
        clamp();
        if (hit) placeUnder(before, px, vw, vh);
    }
    // Naechste Vierteldrehung 0..3 zur aktuellen Blickrichtung — fuer alles, was nur Viertel kennt (Kompass, Ton).
    int quarter() const { return static_cast<int>(std::lround(yaw / (kPi * 0.5f))) & 3; }
};

// Spielstaende vor Devlog 054 tragen die Kamera des Sprite-Renderers: einen Punkt in "View-Welt-Pixeln" der
// Iso-Projektion (Kachel 64x32 px, x = (vx - vy) * 32, y = (vx + vy) * 16) plus die Kartendrehung 0..3, die das
// Tile-Gitter um die Kartenmitte drehte. Das hier ist der eine Rest dieser Projektion: es rechnet den Punkt zurueck
// in das Welt-Tile, auf das die Kamera schaute. Der Yaw dazu ist rot * 90 Grad.
constexpr Vec2 legacyIsoCameraTarget(f32 camX, f32 camY, int rot, IVec2 mapSize) {
    const f32 a = camX / 32.f, b = camY / 16.f;
    const Vec2 v{(a + b) * 0.5f, (b - a) * 0.5f}; // View-Tile
    const f32 w = static_cast<f32>(mapSize.x), h = static_cast<f32>(mapSize.y);
    switch (rot & 3) {
    case 1: return {w - v.y, v.x};
    case 2: return {w - v.x, h - v.y};
    case 3: return {v.y, h - v.x};
    default: return v;
    }
}

} // namespace neuland::gfx
