#pragma once
#include "gfx/math3d.h"

#include <algorithm>
#include <cmath>
#include <vector>

// CPU-seitiger Aufbau von Dreiecksnetzen fuer die 3D-Szene (Devlog 052). SDL-frei: das
// Gelaendenetz (game/terrain3d) wird damit headless gebaut und geprueft, gfx::MeshRenderer laedt es nur hoch.
//
// Ein Vertex ist Position + Farbe — keine Normale: der Fragment-Shader leitet sie aus den Ableitungen der
// Weltposition ab (mesh.frag.hlsl). Das ergibt die facettierte Low-Poly-Schattierung ohne doppelte Ecken und
// macht die Umlaufrichtung der Dreiecke egal (gezeichnet wird ohne Rueckseiten-Culling).
namespace neuland::gfx {

struct MeshVertex {
    f32 x, y, z;
    u32 color;   // R | G<<8 | B<<16 | A<<24, nicht vormultipliziert
    u32 mat = 0; // Material (Devlog 056), siehe unten; 0 = keine Textur
};
static_assert(sizeof(MeshVertex) == 20);

// Material eines Vertex, so wie mesh.frag es liest: Byte 3 nennt die Art, die Bytes 0..2 haengen daran. Alle Ecken
// eines Dreiecks tragen dieselbe Art und (ausser bei kMatSplat) dieselbe Schicht.
//   kMatAuto   Byte 0 = Texturschicht. Die Textur liegt in der Flaeche: u waagerecht, v die Wand bzw. das Dach hinauf
//              (waagerechte Flaechen: u = x, v = z). Fuer Modelle — gerechnet in Modellkoordinaten, die Textur
//              faehrt und dreht sich also mit.
//   kMatPlanar Byte 0 = Texturschicht. Die Textur liegt immer in der Bodenebene (u = x, v = z): Strassen, die dem
//              Gelaende folgen und trotzdem nahtlos aneinanderschliessen sollen.
//   kMatSplat  Gelaende: Bytes 0..2 = Gewichte der Schichten 2, 3, 4 (Sand, Fels, Waldboden), der Rest zu 255 gehoert
//              Schicht 1 (Gras). Die Gewichte werden ueber das Dreieck interpoliert, die Texturen gehen ineinander ueber.
//   kMatBox    Byte 0 = Texturschicht. Die Textur liegt entlang der Koordinatenachse, zu der die Flaeche am ehesten
//              schaut. Fuer Modelle, die in Weltkoordinaten ins Gelaendenetz gebacken sind (Baeume): kMatAuto
//              rechnet mit der Normale, und die ist weit vom Ursprung zu ungenau dafuer.
// Bei kMatAuto/kMatPlanar/kMatBox tauscht Byte 1 != 0 u und v (Brueckenbohlen quer zur Fahrtrichtung).
constexpr u32 kMatAuto = 0, kMatPlanar = 1, kMatSplat = 2, kMatBox = 3;
constexpr u32 matLayer(u32 layer, u32 kind = kMatAuto, bool swapUv = false) { return (layer & 0xFFu) | (swapUv ? 0xFF00u : 0u) | (kind << 24); }
// Byte 2 of kMatBox: height above the foot in 1/255 of kSwayReach tiles. mesh.vert bends such a vertex in the current (water plants).
constexpr f32 kSwayReach = 0.4f;
constexpr u32 matSway(f32 height) { return static_cast<u32>(height <= 0.f ? 0.f : (height >= kSwayReach ? 255.f : height / kSwayReach * 255.f)) << 16; }
constexpr u32 matSplat(u32 sand, u32 rock, u32 forest) { return (sand & 0xFFu) | ((rock & 0xFFu) << 8) | ((forest & 0xFFu) << 16) | (kMatSplat << 24); }

constexpr u32 rgb3(u8 r, u8 g, u8 b, u8 a = 255) {
    return static_cast<u32>(r) | (static_cast<u32>(g) << 8) | (static_cast<u32>(b) << 16) | (static_cast<u32>(a) << 24);
}
// Zwei Farben mischen (t = 0 -> a, 1 -> b), Alpha von a.
constexpr u32 mixRgb(u32 a, u32 b, f32 t) {
    const auto ch = [&](int s) {
        const f32 x = static_cast<f32>((a >> s) & 0xFF), y = static_cast<f32>((b >> s) & 0xFF);
        return static_cast<u32>(x + (y - x) * t + 0.5f) & 0xFFu;
    };
    return ch(0) | (ch(8) << 8) | (ch(16) << 16) | (a & 0xFF000000u);
}
// Helligkeit skalieren (f > 1 heller), Alpha bleibt.
constexpr u32 scaleRgb(u32 c, f32 f) {
    const auto ch = [&](int s) {
        const f32 x = static_cast<f32>((c >> s) & 0xFF) * f;
        return static_cast<u32>(x > 255.f ? 255.f : x) & 0xFFu;
    };
    return ch(0) | (ch(8) << 8) | (ch(16) << 16) | (c & 0xFF000000u);
}

// Lokales Koordinatensystem auf der Bodenebene: lokal (x, y, z) -> Welt. Fuer gedrehte Gebaeude (Vierteldrehungen
// des Footprints) und Einheiten mit Fahrtrichtung.
struct Xform {
    Vec3 o{};           // Ursprung in der Welt
    Vec2 ax{1.f, 0.f};  // Welt-(x, z) der lokalen x-Achse
    Vec2 az{0.f, 1.f};  // Welt-(x, z) der lokalen z-Achse
    constexpr Vec3 apply(Vec3 l) const { return {o.x + ax.x * l.x + az.x * l.z, o.y + l.y, o.z + ax.y * l.x + az.y * l.z}; }

    // Gebaeude mit Footprint w x h (ungedreht), Ursprung des *gedrehten* Footprints bei `origin`. Die Abbildung ist
    // eine Vierteldrehung des Rechtecks in sich: r = 1 -> (x, y) -> (y, w - x) usw. — ein um r gedrehtes Gebaeude
    // sieht aus wie das ungedrehte, wenn die Kamera r Viertel weitergewandert ist.
    static constexpr Xform footprint(Vec3 origin, f32 w, f32 h, int r) {
        switch (r & 3) {
        case 1: return {{origin.x, origin.y, origin.z + w}, {0.f, -1.f}, {1.f, 0.f}};
        case 2: return {{origin.x + w, origin.y, origin.z + h}, {-1.f, 0.f}, {0.f, -1.f}};
        case 3: return {{origin.x + h, origin.y, origin.z}, {0.f, 1.f}, {-1.f, 0.f}};
        default: return {origin, {1.f, 0.f}, {0.f, 1.f}};
        }
    }
    // Einheit an `pos`, lokale x-Achse zeigt in Richtung `dir` (Welt-(x, z), nicht normiert).
    static Xform heading(Vec3 pos, Vec2 dir) {
        const f32 l = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        const Vec2 d = l > 1e-6f ? Vec2{dir.x / l, dir.y / l} : Vec2{1.f, 0.f};
        return {pos, d, {-d.y, d.x}};
    }
};

struct MeshBuilder {
    std::vector<MeshVertex> verts;
    std::vector<u32> indices;

    // Farbmodifikation fuer alles, was danach kommt: Mischung mit `tint` (Staerke t) und optional festes Alpha.
    // So entstehen Ghost (einfarbig, halbtransparent), Auswahl (aufgehellt) und Treffer-Toenung aus demselben Modell.
    u32 tint = 0;
    f32 tintT = 0.f;
    int alpha = -1; // -1 = Alpha der Farbe behalten
    // Material fuer alles, was danach kommt (matLayer/matSplat). `mat2` gilt fuer die Flaechen in der Zweitfarbe
    // eines Koerpers: Deckel eines Quaders oder Kegelstumpfs, Giebeldreiecke eines Satteldachs.
    u32 mat = 0, mat2 = 0;

    void clear() {
        verts.clear();
        indices.clear();
        resetTint();
        mat = mat2 = 0;
    }
    void setMaterial(u32 m) { mat = mat2 = m; }
    void setMaterial(u32 m, u32 second) {
        mat = m;
        mat2 = second;
    }
    void setTint(u32 color, f32 t, int a = -1) {
        tint = color;
        tintT = t;
        alpha = a;
    }
    void resetTint() {
        tintT = 0.f;
        alpha = -1;
    }
    bool empty() const { return indices.empty(); }

    u32 v(Vec3 p, u32 color) {
        if (tintT > 0.f) color = mixRgb(color, tint, tintT);
        if (alpha >= 0) color = (color & 0x00FFFFFFu) | (static_cast<u32>(alpha) << 24);
        verts.push_back({p.x, p.y, p.z, color, mat});
        return static_cast<u32>(verts.size() - 1);
    }
    void tri(u32 a, u32 b, u32 c) {
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(c);
    }
    void tri(Vec3 a, Vec3 b, Vec3 c, u32 color) { tri(v(a, color), v(b, color), v(c, color)); }
    // Viereck a-b-c-d (umlaufend).
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, u32 color) {
        const u32 i = v(a, color);
        v(b, color);
        v(c, color);
        v(d, color);
        tri(i, i + 1, i + 2);
        tri(i, i + 2, i + 3);
    }
    // Waagerechtes Rechteck auf Hoehe y (lokal).
    void flat(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 y, u32 color) {
        quad(xf.apply({x0, y, z0}), xf.apply({x0, y, z1}), xf.apply({x1, y, z1}), xf.apply({x1, y, z0}), color);
    }
    // Quader ohne Boden: vier Waende + Deckel. Die Schattierung der Seiten kommt aus dem Shader, nicht aus der Farbe.
    void box(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1, u32 side, u32 top) {
        const Vec3 a = xf.apply({x0, y0, z0}), b = xf.apply({x1, y0, z0}), c = xf.apply({x1, y0, z1}), d = xf.apply({x0, y0, z1});
        const Vec3 e = xf.apply({x0, y1, z0}), f = xf.apply({x1, y1, z0}), g = xf.apply({x1, y1, z1}), h = xf.apply({x0, y1, z1});
        quad(a, b, f, e, side);
        quad(b, c, g, f, side);
        quad(c, d, h, g, side);
        quad(d, a, e, h, side);
        second([&] { quad(e, f, g, h, top); });
    }
    void box(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1, u32 color) { box(xf, x0, z0, x1, z1, y0, y1, color, color); }
    // Quader, dessen Oberkante sich je Seite um `taper` nach innen zieht (Turm, Schornstein).
    void taperedBox(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1, f32 taper, u32 side, u32 top) {
        const Vec3 a = xf.apply({x0, y0, z0}), b = xf.apply({x1, y0, z0}), c = xf.apply({x1, y0, z1}), d = xf.apply({x0, y0, z1});
        const Vec3 e = xf.apply({x0 + taper, y1, z0 + taper}), f = xf.apply({x1 - taper, y1, z0 + taper});
        const Vec3 g = xf.apply({x1 - taper, y1, z1 - taper}), h = xf.apply({x0 + taper, y1, z1 - taper});
        quad(a, b, f, e, side);
        quad(b, c, g, f, side);
        quad(c, d, h, g, side);
        quad(d, a, e, h, side);
        second([&] { quad(e, f, g, h, top); });
    }
    // Fluegelkreuz: `count` flache Fluegel in der Ebene durch `c`, aufgespannt von e1/e2 (orthonormal), jeder von
    // Radius r0 bis r1 und `width` breit.
    void blades(Vec3 c, Vec3 e1, Vec3 e2, int count, f32 r0, f32 r1, f32 width, u32 color) {
        for (int k = 0; k < count; ++k) {
            const f32 a = static_cast<f32>(k) * (2.f * kPi / static_cast<f32>(count));
            const Vec3 d = e1 * std::cos(a) + e2 * std::sin(a);
            const Vec3 p = (e2 * std::cos(a) - e1 * std::sin(a)) * (width * 0.5f);
            quad(c + d * r0 - p, c + d * r0 + p, c + d * r1 + p, c + d * r1 - p, color);
        }
    }
    // Scheibe (Rad): Prisma mit `sides` Seiten um die Achse `n` durch `c`, Radius r, Dicke `width`.
    void disc(Vec3 c, Vec3 n, Vec3 e1, Vec3 e2, f32 r, f32 width, int sides, u32 color) {
        const u32 first = static_cast<u32>(verts.size());
        const Vec3 h = n * (width * 0.5f);
        for (int i = 0; i < sides; ++i) {
            const f32 a = static_cast<f32>(i) * (2.f * kPi / static_cast<f32>(sides));
            const Vec3 d = (e1 * std::cos(a) + e2 * std::sin(a)) * r;
            v(c + d - h, color);
            v(c + d + h, color);
        }
        const u32 c0 = v(c - h, color), c1 = v(c + h, color);
        for (int i = 0; i < sides; ++i) {
            const u32 a0 = first + static_cast<u32>(i) * 2, a1 = first + static_cast<u32>((i + 1) % sides) * 2;
            tri(a0, a1, a1 + 1);
            tri(a0, a1 + 1, a0 + 1);
            tri(a0, a1, c0);
            tri(a0 + 1, a1 + 1, c1);
        }
    }
    // Satteldach ueber dem Rechteck: First entlang der lokalen x-Achse (alongX) oder z-Achse, Traufe auf yEave,
    // First auf yRidge. Die Giebeldreiecke bekommen die Wandfarbe.
    void gableRoof(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 yEave, f32 yRidge, bool alongX, u32 roof, u32 gable) {
        if (alongX) {
            const f32 zm = (z0 + z1) * 0.5f;
            const Vec3 r0 = xf.apply({x0, yRidge, zm}), r1 = xf.apply({x1, yRidge, zm});
            const Vec3 a = xf.apply({x0, yEave, z0}), b = xf.apply({x1, yEave, z0}), c = xf.apply({x1, yEave, z1}), d = xf.apply({x0, yEave, z1});
            quad(a, b, r1, r0, roof);
            quad(c, d, r0, r1, roof);
            second([&] {
                tri(a, r0, d, gable);
                tri(b, c, r1, gable);
            });
        } else {
            const f32 xm = (x0 + x1) * 0.5f;
            const Vec3 r0 = xf.apply({xm, yRidge, z0}), r1 = xf.apply({xm, yRidge, z1});
            const Vec3 a = xf.apply({x0, yEave, z0}), b = xf.apply({x1, yEave, z0}), c = xf.apply({x1, yEave, z1}), d = xf.apply({x0, yEave, z1});
            quad(d, a, r0, r1, roof);
            quad(b, c, r1, r0, roof);
            second([&] {
                tri(a, b, r0, gable);
                tri(c, d, r1, gable);
            });
        }
    }
    // Zeltdach (Pyramide) ueber dem Rechteck.
    void pyramid(const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 yBase, f32 yTop, u32 color) {
        const Vec3 t = xf.apply({(x0 + x1) * 0.5f, yTop, (z0 + z1) * 0.5f});
        const Vec3 a = xf.apply({x0, yBase, z0}), b = xf.apply({x1, yBase, z0}), c = xf.apply({x1, yBase, z1}), d = xf.apply({x0, yBase, z1});
        tri(a, b, t, color);
        tri(b, c, t, color);
        tri(c, d, t, color);
        tri(d, a, t, color);
    }
    // Kegel (Baum, Turmdach) bzw. mit rTop > 0 ein Kegelstumpf/Prisma (Turm); `sides` Seiten, ohne Boden.
    void cone(Vec3 base, f32 rBase, f32 rTop, f32 height, int sides, u32 color, u32 top = 0) {
        const u32 first = static_cast<u32>(verts.size());
        const bool frustum = rTop > 0.f;
        for (int i = 0; i < sides; ++i) {
            const f32 a = static_cast<f32>(i) * (2.f * kPi / static_cast<f32>(sides));
            const f32 cx = std::cos(a), cz = std::sin(a);
            v({base.x + cx * rBase, base.y, base.z + cz * rBase}, color);
            if (frustum) v({base.x + cx * rTop, base.y + height, base.z + cz * rTop}, color);
        }
        if (!frustum) {
            const u32 apex = v({base.x, base.y + height, base.z}, color);
            for (int i = 0; i < sides; ++i) tri(first + static_cast<u32>(i), first + static_cast<u32>((i + 1) % sides), apex);
            return;
        }
        for (int i = 0; i < sides; ++i) {
            const u32 a0 = first + static_cast<u32>(i) * 2, a1 = first + static_cast<u32>((i + 1) % sides) * 2;
            tri(a0, a1, a1 + 1);
            tri(a0, a1 + 1, a0 + 1);
        }
        // Deckel als Faecher. Er teilt sich die oberen Ecken mit dem Mantel und traegt deshalb dessen Material.
        const u32 cap = v({base.x, base.y + height, base.z}, top ? top : color);
        for (int i = 0; i < sides; ++i) tri(first + static_cast<u32>(i) * 2 + 1, first + static_cast<u32>((i + 1) % sides) * 2 + 1, cap);
    }

private:
    template <class F>
    void second(F&& f) { // die Flaechen in der Zweitfarbe tragen mat2
        const u32 keep = mat;
        mat = mat2;
        f();
        mat = keep;
    }
};

} // namespace neuland::gfx
