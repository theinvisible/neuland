#pragma once
#include "core/types.h"

#include <string>
#include <string_view>
#include <vector>

// Reine Daten aus assets/defs/animations.json — kein SDL und kein gfx, damit anno_core sie kennen darf
// (Muster: data/audio_defs.h). Welche Sprite-Dateien es dazu gibt, loest erst Game::init auf; die
// SpriteLibrary gehoert nicht in diese Schicht.
//
// Zahlen statt Code (Eiserne Regel 4): Bildzahl und Drehrichtung stecken in den Dateien, Tempo und
// Ankerpunkt hier. Eine neue Animation ist damit ein Eintrag plus ein paar SVGs, kein neuer C++-Pfad.
namespace anno::data {

// Woher die Phase 0..1 einer Bildfolge kommt. Reihenfolge und Bedeutung spiegeln anno::AnimDrive
// (game/anim.h) — data darf game/ nicht includen, deshalb zwei Enums statt eines.
enum class AnimDriveDef : u8 {
    Work,     // Produktionsfortschritt des Gebaeudes (Muehlenfluegel, Saegeblatt)
    Distance, // zurueckgelegte Strecke einer Einheit (Karrenrad, Schrittfolge)
    Time,     // freilaufende Echtzeit mit Versatz je Objekt (Rauch, Flagge)
};
// "work" / "distance" / "time"; unbekannte Namen liefern `def`.
AnimDriveDef animDriveByName(std::string_view name, AnimDriveDef def);

// Gemeinsamer Kern jeder Bildfolge.
struct AnimClipDef {
    std::string sprite;                        // Basisname relativ zu assets/svg, z.B. "units/cart"
    AnimDriveDef drive = AnimDriveDef::Work;
    f32 cycles = 1.f;                          // Work: Umlaeufe je Produktionszyklus (ganzzahlig = nahtloser Wrap)
    f32 period = 1.f;                          // Distance: Tiles je Umlauf · Time: Sekunden je Umlauf
    bool active() const { return !sprite.empty(); }
};

// Bildfolge einer beweglichen Einheit.
struct AnimUnitDef : AnimClipDef {
    std::string id;   // "cart", "walker" — wofuer der Renderer sie nachschlaegt
    int dirs = 1;     // Blickrichtungen: 1 richtungslos, 4 achsenparallel (Strassen), 8 wie Schiffe
};

// Animierter Anbau ueber einem Gebaeude. Der Anker steht in Footprint-Koordinaten plus Hoehe in
// Welt-Pixeln — dieselbe Beschreibung wie das billboard() in tools/gen-sprites/gen_rot.py, damit er
// bei Karten- und Gebaeudedrehung von selbst mitwandert.
struct AnimOverlayDef : AnimClipDef {
    f32 ax = 0.f, ay = 0.f, az = 0.f;
};

struct AnimBuildingDef {
    AnimClipDef clip;      // Bildfolge *statt* des Basis-Sprites (Felder, Getreidewogen) — heute leer
    AnimOverlayDef overlay; // zusaetzliches Sprite darueber (Muehlenfluegel)
};

struct AnimDefs {
    std::vector<AnimUnitDef> units;
    std::vector<AnimBuildingDef> buildings; // Index = Gebaeude-Def-Index, immer so lang wie Defs::buildings()

    const AnimUnitDef* unit(std::string_view id) const {
        for (const AnimUnitDef& u : units)
            if (u.id == id) return &u;
        return nullptr;
    }
};

} // namespace anno::data
