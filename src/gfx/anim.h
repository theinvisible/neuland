#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/iso.h"
#include "gfx/sprite_library.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

// Sprite-Animation (Devlog 045). Reiner *Ansichts*code: die Sim kennt keine Animationsphase, sie wird je Frame
// aus dem Snapshot abgeleitet (Gebaeude: Building::progress, Einheiten: zurueckgelegte Strecke) oder aus der
// Echtzeituhr. Damit gibt es nichts zu speichern, nichts zu sichern und nichts, was den worldHash beruehrt.
//
// Namenskonvention der Dateien (README):   <name>[_<dir>][_a<frame>][_r<rot>].svg
//   _<dir>    Blickrichtung, Index = *View*-Richtung (ViewRot::heading4 / heading8)
//   _a<frame> Animationsbild 1..N; Bild 0 ist die Datei *ohne* Suffix
//   _r<rot>   Kartendrehungs-Variante (Devlog 034, SpriteLibrary::findRotated)
// Die drei Achsen sind orthogonal und komponieren: units/cart_2_a3.svg, buildings/mill_a3_r1.svg. Fehlt eine
// Achse, greift ihr Rueckfall — ein Sprite ohne _a1 ist eine Bildfolge der Laenge 1 und verhaelt sich wie bisher.
namespace anno::gfx {

// Phase 0..1 aus einem fortlaufenden Wert (Sekunden, Tiles, Fortschritt) und einer Periode.
// Nur inline, nicht constexpr: std::floor ist erst in C++23 constexpr — gfx::entityDepth ist aus demselben Grund inline.
inline f32 animPhase(f32 value, f32 period) {
    if (!(period > 0.f)) return 0.f; // auch NaN faellt hierher
    const f32 t = value / period;
    const f32 f = t - std::floor(t);
    return f < 0.f || f >= 1.f ? 0.f : f; // floor() rettet negative Werte, der Clamp die Rundung bei |t| gross
}

// Bildindex aus der Phase. Wickelt auch negative Phasen und genau 1.0 sauber auf 0..count-1.
inline u32 animFrameAt(u32 count, f32 phase) {
    if (count <= 1) return 0;
    const f32 p = animPhase(phase, 1.f);
    const auto i = static_cast<u32>(p * static_cast<f32>(count));
    return i < count ? i : count - 1;
}

// Dateiname des Bildes: Bild 0 ist der Basisname, ab 1 haengt _a<k> an.
inline std::string animFrameName(std::string_view name, u32 frame) {
    std::string s(name);
    if (frame > 0) {
        s += "_a";
        s += std::to_string(frame);
    }
    return s;
}

// Eine Bildfolge. frames[0] ist das Basis-Sprite; jedes Bild traegt seine eigenen Drehvarianten, damit
// Bildwechsel und Kartendrehung sich nicht in die Quere kommen.
struct AnimClip {
    std::vector<RotatedSprite> frames;

    bool valid() const { return !frames.empty() && frames[0].valid(); }
    u32 count() const { return static_cast<u32>(frames.size()); }
    const RotatedSprite& at(u32 frame) const { return frames[frame < frames.size() ? frame : 0]; }
    const RotatedSprite& base() const { return frames.front(); }
};

// Ein RotatedSprite ohne Drehverhalten: in allen vier Ansichten dasselbe Bild, nie gespiegelt.
inline RotatedSprite unrotatedSprite(SpriteId id) {
    RotatedSprite rs;
    for (int k = 0; k < 4; ++k) rs.id[k] = id;
    return rs;
}

// Bildfolge suchen: <name>, dann <name>_a1, _a2, ... bis zur ersten Luecke.
//
// `rotated` entscheidet ueber die Kartendrehung und ist die Stelle, an der man sich am leichtesten vertut:
// findRotated setzt als Rueckfall mirror[1] = mirror[3] = true. Fuer ein *richtungsabhaengiges* Sprite
// (Karren, Laeufer: die Drehung steckt schon im Richtungsindex) und fuer ein *Billboard* (Muehlenfluegel:
// steht in jeder Ansicht frontal) waere dieser Spiegel-Rueckfall falsch. Deshalb:
//   Gebaeude-Basisbilder -> rotated = true,  Einheiten und Overlays -> rotated = false.
inline AnimClip findClip(const SpriteLibrary& lib, std::string_view name, bool rotated, u32 maxFrames = 32) {
    AnimClip clip;
    for (u32 k = 0; k < maxFrames; ++k) {
        const std::string fn = animFrameName(name, k);
        RotatedSprite rs;
        if (rotated) {
            rs = lib.findRotated(fn);
        } else if (const SpriteId id = lib.find(fn); id != kInvalidSprite) {
            rs = unrotatedSprite(id);
        }
        if (!rs.valid()) break;
        clip.frames.push_back(rs);
    }
    return clip;
}

// Region des aktiven Bildes, mit Rueckfall auf Bild 0. Die SpriteLibrary liefert fuer noch nicht gerasterte
// Sprites eine ungueltige Region, die der Batch stillschweigend verwirft — bei einer Bildfolge hiesse das
// "Bild 4 fehlt, das Objekt blinkt". Bild 0 ist beim ersten Zeichnen ohnehin angefordert worden, also steht
// die Silhouette still statt zu verschwinden. `get()` reiht das fehlende Bild dabei dringend ein.
inline const SpriteRegion& clipRegion(SpriteLibrary& lib, const AnimClip& clip, int k, f32 scale, u32 frame) {
    const SpriteRegion& r = lib.get(clip.at(frame).id[k & 3], scale);
    if (r.valid()) return r;
    return lib.get(clip.base().id[k & 3], scale);
}

// --- Overlays (Anbauten) ----------------------------------------------------------------------------
//
// Ein Overlay ist ein zusaetzliches, *mittenverankertes* Sprite ueber einem Gebaeude: Muehlenfluegel heute,
// Rauch, Saegeblatt, Flagge spaeter. Der Anker steht in Footprint-Koordinaten plus Hoehe in Welt-Pixeln —
// dieselbe Beschreibung, die tools/gen-sprites/gen_rot.py fuer sein `billboard()` benutzt. Dadurch wandert
// er bei Karten- und Gebaeudedrehung automatisch mit, statt vier vorberechnete Pixel-Offsets zu brauchen.
struct AnimAnchor {
    f32 fx = 0, fy = 0; // Footprint-Koordinaten (0..w, 0..h), wie in gen_rot.py
    f32 z = 0;          // Hoehe ueber der Bodenebene in Welt-Pixeln
};

// Footprint-lokaler Punkt -> View-Tile-Koordinate, gleiche Formeln wie gen_rot.py::rot_local.
constexpr Vec2 rotFootprintPoint(Vec2 p, int k, IVec2 defFp) {
    const f32 w = static_cast<f32>(defFp.x), h = static_cast<f32>(defFp.y);
    switch (k & 3) {
    case 1: return {p.y, w - p.x};
    case 2: return {w - p.x, h - p.y};
    case 3: return {h - p.y, p.x};
    default: return p;
    }
}

// Ankerpunkt eines Gebaeudes in View-Tiles. `vOrigin` ist der View-Ursprung (ViewRot::toViewRect), `defFp` der
// *ungedrehte* Footprint der Def, `k` = (Building::rot + ViewRot::r) & 3.
//
// `drawn`/`mirror` beschreiben, welches Bild tatsaechlich auf dem Schirm landet (RotatedSprite): liegt fuer k
// keine gezeichnete Variante vor, wird das Basisbild benutzt — dann gilt dessen Geometrie (k = 0), und der
// Spiegel-Rueckfall fuer 90/270 Grad transponiert die lokale Lage (x <-> y), weil die horizontale Spiegelung
// (vx - vy) umdreht und (vx + vy) stehen laesst.
constexpr Vec2 footprintPointToView(IVec2 vOrigin, IVec2 defFp, int k, bool drawn, bool mirror, Vec2 p) {
    Vec2 l = rotFootprintPoint(p, drawn ? k : 0, defFp);
    if (mirror) l = {l.y, l.x};
    return toVec2(vOrigin) + l;
}

// Sortiertiefe eines Overlays: unmittelbar ueber allen Streifen des eigenen Gebaeudes, aber unter allem, was
// ein Band weiter vorn liegt. Der vorderste Footprint-Tile hat die groesste Summe, seine Streifentiefe ist
// Summe + 0.5 (footprintStripDepth); +0.25 darueber ist das einzige freie Fenster:
//   eigene Streifen      Summe + 0.5    darunter
//   Einheiten im Band    < Summe + 0.75 darunter (entityDepth ist nach oben offen)
//   hohes Terrain davor  Summe + 1      darueber
//   Gebaeude davor       Summe + 1.5    darueber
// Gleichstand gibt es mit overlayDepth() der Radius-Rauten des naechsten Bandes (ebenfalls Summe + 0.75).
// Den entscheidet die stabile Sortierung des Batches (Radix, M23.1) nach Einfuegereihenfolge: die Rauten kommen aus der Tile-
// Schleife, also vor prepareBuildings, und landen damit unter dem Overlay — genau richtig fuer eine flache
// Bodenraute unter einem Objekt, das Meter ueber dem Boden haengt.
constexpr f32 overlayAnchorDepth(IVec2 vOrigin, IVec2 vFp) {
    return tileDepth(vOrigin + vFp - IVec2{1, 1}) + 0.75f;
}

} // namespace anno::gfx
